#pragma once
#include "timer.hpp"
#include <cstdint>
#include <optional>
#include <algorithm>

namespace qpc {
// Локальные предпочтения родителя — не активный лимит на сервере.
inline constexpr int defaultClientLimit=7200;
inline constexpr std::int64_t clientOnlineMs=12000;
inline constexpr std::int64_t clientReplayHoldMs=32000;
inline bool validClientLimit(int seconds){return seconds>=60&&seconds<=86400&&seconds%60==0;}
inline int normalizeClientLimit(int seconds){return validClientLimit(seconds)?seconds:defaultClientLimit;}
inline std::optional<int> clientDuration(int hours,int minutes){
    if(hours<0||hours>24||minutes<0||minutes>59||(hours==24&&minutes))return {};
    return hours*3600+minutes*60; // 0 — допустимый черновик, но не команда.
}
enum class DeviceKind { Unknown, Desktop, Android };
enum class AppPolicyStatus { None, Waiting, Ready, Suspended, Fault, Invalid };
enum class ClientClockStatus { Session, ScreenIdle, Counting, Paused, Unknown, Invalid };
enum class StorageHealth { Unknown, Committed, Pending, Failed, Invalid };
inline constexpr StorageHealth storageHealth(bool saved,bool saving,bool failed){
    if(int(saved)+int(saving)+int(failed)>1)return StorageHealth::Invalid;
    return saved?StorageHealth::Committed:saving?StorageHealth::Pending:
        failed?StorageHealth::Failed:StorageHealth::Unknown;
}
struct ClientObservation {
    DeviceKind kind=DeviceKind::Unknown;
    int state=Timer::Idle;
    int remaining=0;
    std::int64_t issued=0;
    bool canLock=false,canStart=false,reminderOnly=false;
    AppPolicyStatus appPolicy=AppPolicyStatus::None;
    ClientClockStatus clock=ClientClockStatus::Session;
    StorageHealth storage=StorageHealth::Unknown;
};
inline bool validObservation(const ClientObservation& o){
    if((o.kind!=DeviceKind::Desktop&&o.kind!=DeviceKind::Android)||o.issued<=0
        ||(o.reminderOnly&&o.kind!=DeviceKind::Android)
        ||o.state<Timer::Idle||o.state>Timer::Expired||o.remaining<0||o.remaining>86400)return false;
    if(o.clock==ClientClockStatus::Invalid||o.storage==StorageHealth::Invalid)return false;
    if(o.clock!=ClientClockStatus::Session){
        if(o.kind!=DeviceKind::Android||!o.reminderOnly)return false;
        if((o.clock==ClientClockStatus::ScreenIdle)==(o.state==Timer::Running))return false;
    }
    if(o.appPolicy==AppPolicyStatus::Invalid)return false;
    if(o.appPolicy!=AppPolicyStatus::None&&(o.kind!=DeviceKind::Android||!o.reminderOnly))return false;
    if(o.appPolicy==AppPolicyStatus::Suspended&&o.state!=Timer::Locked&&o.state!=Timer::Expired)return false;
    if(o.appPolicy==AppPolicyStatus::Fault&&o.canLock)return false;
    if(o.state==Timer::Locked)return o.remaining<=60;
    if(o.state==Timer::Idle||o.state==Timer::Expired)return o.remaining==0;
    return true;
}
class ClientDeviceState {
    int saved_=defaultClientLimit,draft_=defaultClientLimit;
    DeviceKind known_=DeviceKind::Unknown;
    std::optional<ClientObservation> last_;
    std::int64_t seen_=0;
public:
    // Обновление проверенной записи не уничтожает незаписанный черновик.
    void syncSaved(int seconds,DeviceKind kind){
        const auto normalized=normalizeClientLimit(seconds);
        if(draft_==saved_)draft_=normalized;
        saved_=normalized;
        if(!last_)known_=kind;
    }
    int saved()const{return saved_;}
    int draft()const{return draft_;}
    bool dirty()const{return saved_!=draft_;}
    bool draftValid()const{return validClientLimit(draft_);}
    bool edit(int hours,int minutes){
        const auto d=clientDuration(hours,minutes);if(!d)return false;draft_=*d;return true;
    }
    void discard(){draft_=saved_;}
    // Вызывать только после проверки HMAC ключом данного UUID и временного окна QPC5.
    bool observe(const ClientObservation& o,std::int64_t nowMs){
        if(!validObservation(o)||nowMs<0)return false;
        if(last_){
            if(nowMs<seen_)return false;
            // Дубликаты (в том числе с другого интерфейса) не продлевают online.
            // После 32 секунд тишины можно принять исправленное время сервера.
            if(nowMs-seen_<clientReplayHoldMs&&o.issued<=last_->issued)return false;
        }
        last_=o;seen_=nowMs;known_=o.kind;return true;
    }
    void invalidate(){last_.reset();seen_=0;}
    bool online(std::int64_t nowMs)const{
        return last_&&nowMs>=seen_&&nowMs-seen_<=clientOnlineMs;
    }
    DeviceKind kind()const{return known_;}
    std::optional<ClientObservation> current(std::int64_t nowMs)const{
        if(!online(nowMs))return {};
        return last_;
    }
    std::optional<int> remaining(std::int64_t nowMs)const{
        if(!online(nowMs))return {};
        if(last_->state!=Timer::Running&&last_->state!=Timer::Locked)return {};
        // For active-screen mode the parent has no evidence of activity
        // between packets. Only use the authenticated reported remainder.
        if(last_->state==Timer::Running&&last_->clock!=ClientClockStatus::Session)return last_->remaining;
        const auto elapsed=(nowMs-seen_)/1000;
        return static_cast<int>(std::max<std::int64_t>(0,last_->remaining-elapsed));
    }
    bool commandAllowed(bool lock,std::int64_t nowMs)const{
        return online(nowMs)&&(lock?last_->canLock:last_->canStart&&draftValid());
    }
};
}
