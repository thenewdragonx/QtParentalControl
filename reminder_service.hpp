#pragma once
#include "server_runtime.hpp"
#include <cstdint>
#include <optional>

namespace qpc {
// Portable orchestration of a *visible* foreground reminder service.
// The Android bridge (0.7.0) provides permission/notification,
// serialized storage/network calls, and calls these methods on one owner loop.
enum class ServicePhase { Stopped, WaitingForeground, Loading, StartingNetwork, Online, Offline, Faulted, Stopping };
struct ServiceTicket {
    std::uint64_t generation=0,operation=0;
    bool operator==(const ServiceTicket&)const=default;
};
class ReminderService final {
    ServicePhase phase_=ServicePhase::Stopped;
    ServiceTicket ticket_{};
    std::optional<ServerRuntime> runtime_;
    void transition(ServicePhase p){phase_=p;++ticket_.operation;}
    bool matches(ServiceTicket t,ServicePhase p)const{return t==ticket_&&phase_==p;}
    bool running()const{
        return runtime_&&!runtime_->stopped()&&(phase_==ServicePhase::StartingNetwork||
            phase_==ServicePhase::Online||phase_==ServicePhase::Offline);
    }
public:
    struct Write {
        std::uint64_t generation;
        ServerRuntime::WriteJob job;
    };
    struct Stop {
        ServiceTicket ticket;
        std::optional<Snapshot> finalSnapshot;
    };
    ServicePhase phase()const{return phase_;}
    ServiceTicket ticket()const{return ticket_;}
    // Explicit action in the foreground UI; no automatic boot/restart.
    std::optional<ServiceTicket> begin(bool userInitiated){
        if(!userInitiated||phase_!=ServicePhase::Stopped)return {};
        ++ticket_.generation;transition(ServicePhase::WaitingForeground);
        return ticket_;
    }
    bool foregroundResult(ServiceTicket t,bool visibleNotificationReady){
        if(!matches(t,ServicePhase::WaitingForeground))return false;
        transition(visibleNotificationReady?ServicePhase::Loading:ServicePhase::Faulted);
        return true;
    }
    // The adapter must validate identity, load the protected key and durable
    // initial snapshot before calling this. No network before successful load.
    bool storageResult(ServiceTicket t,bool ok,Timer::Clock::time_point raw,
                       std::int64_t wall,const std::optional<Snapshot>& saved={},bool damaged=false,std::optional<std::int64_t> boot={}){
        if(!matches(t,ServicePhase::Loading))return false;
        if(!ok||wall<1||wall>maxWallMs||!saved||!validSnapshot(*saved)){
            transition(ServicePhase::Faulted);return true;
        }
        runtime_.emplace(RuntimeMode::Reminder,raw,wall,saved,damaged,boot);
        runtime_->checkpoint(wall,true);
        transition(ServicePhase::StartingNetwork);return true;
    }
    bool networkResult(ServiceTicket t,bool ok){
        if(!matches(t,ServicePhase::StartingNetwork))return false;
        transition(ok?ServicePhase::Online:ServicePhase::Offline);return true;
    }
    bool networkLost(ServiceTicket t){
        if(!matches(t,ServicePhase::Online))return false;
        transition(ServicePhase::Offline);return true;
    }
    std::optional<ServiceTicket> retryNetwork(){
        if(phase_!=ServicePhase::Offline||!runtime_)return {};
        transition(ServicePhase::StartingNetwork);return ticket_;
    }
    bool canAnnounce(ServiceTicket t)const{return matches(t,ServicePhase::Online);}
    // Only a command authenticated by QPC5 for this listener can enter here.
    bool command(ServiceTicket t,bool lock,int seconds,Timer::Clock::time_point raw,
                 std::int64_t wall,ReminderPort& reminders,const std::optional<ScreenSample>& sample=noScreenSample,std::optional<std::int64_t> boot={}){
        if(!matches(t,ServicePhase::Online)||!running()||(!lock&&(seconds<1||seconds>86400))||(lock&&seconds!=0))return false;
        if(wall<1||wall>maxWallMs)return false;
        runtime_->advance(raw,wall,sample,boot);
        if(!runtime_->command(lock,seconds))return false;
        runtime_->checkpoint(wall,true);runtime_->dispatchReminder(reminders);return true;
    }
    // The timer remains local even without LAN. UI visibility is not a tick
    // condition. Use elapsed clocks, not a count of delivered timer events.
    bool tick(Timer::Clock::time_point raw,std::int64_t wall,ReminderPort& reminders,const std::optional<ScreenSample>& sample=noScreenSample,std::optional<std::int64_t> boot={}){
        if(!running()||wall<1||wall>maxWallMs)return false;
        runtime_->advance(raw,wall,sample,boot);runtime_->checkpoint(wall);
        runtime_->dispatchReminder(reminders);return true;
    }
    ClockMode clockMode()const{return running()?runtime_->clockMode():ClockMode::Session;}
    ScreenStatus screenStatus()const{return running()?runtime_->screenStatus():ScreenStatus::Unknown;}
    bool canChangeClockMode()const{return running()&&runtime_->canChangeClockMode();}
    bool setClockMode(ClockMode mode,std::int64_t wall){
        if(!canChangeClockMode()||wall<1||wall>maxWallMs||!runtime_->setClockMode(mode))return false;
        runtime_->checkpoint(wall,true);return true;
    }
    std::optional<Snapshot> state(std::int64_t wall)const{
        if(!running())return {};
        return runtime_->snapshot(wall);
    }
    std::optional<Write> takeWrite(){
        if(!running())return {};
        auto job=runtime_->takeWrite();if(!job)return {};
        return Write{ticket_.generation,*job};
    }
    // Save completion is valid across network retries within the same run,
    // but must not acknowledge a different service instance after restart.
    bool completeWrite(std::uint64_t generation,std::uint64_t revision,bool ok,
                       std::optional<Timer::Clock::time_point> completedAt={}){
        return running()&&generation==ticket_.generation&&runtime_->completeWrite(revision,ok,completedAt);
    }
    std::optional<WriteState> writeState()const{
        if(!running())return {};
        return runtime_->writeState();
    }
    std::optional<Stop> requestStop(Timer::Clock::time_point raw,std::int64_t wall,const std::optional<ScreenSample>& sample=noScreenSample,std::optional<std::int64_t> boot={}){
        if(phase_==ServicePhase::Stopped||phase_==ServicePhase::Stopping)return {};
        std::optional<Snapshot> final;
        if(runtime_)final=runtime_->stop(raw,wall,sample,boot);
        transition(ServicePhase::Stopping);
        return Stop{ticket_,final};
    }
    // The adapter closes networking, drains storage, saves final snapshot
    // when present, removes the notification and releases its profile lock.
    bool stopped(ServiceTicket t){
        if(!matches(t,ServicePhase::Stopping))return false;
        runtime_.reset();transition(ServicePhase::Stopped);return true;
    }
};
}
