#pragma once
#include "timer.hpp"
#include "screen_time.hpp"
#include <array>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace qpc {
using Millis=std::chrono::milliseconds;
inline constexpr std::int64_t dayMs=86400000;
inline constexpr std::int64_t maxWallMs=253402300799999LL;
// Android elapsedRealtime is boot-local, not a timestamp persisted on disk.
inline std::optional<std::int64_t> validBootReading(std::optional<std::int64_t> boot){
    return boot&&*boot>0&&*boot<=maxWallMs?boot:std::nullopt;
}
// Логический монотонный отсчёт: учитывает сон даже на ОС, где steady_clock останавливается.
// При переводе часов назад не выдаёт дополнительное время; перевод вперёд может сократить лимит.
class ElapsedClock {
    Timer::Clock::time_point lastRaw_, logical_{};
    std::int64_t lastWall_;
    std::optional<std::int64_t> lastBoot_;
    Millis gap_{};
public:
    ElapsedClock(Timer::Clock::time_point raw,std::int64_t wall,
                 std::optional<std::int64_t> boot={}):lastRaw_(raw),lastWall_(wall),lastBoot_(validBootReading(boot)){}
    Timer::Clock::time_point advance(Timer::Clock::time_point raw,std::int64_t wall,
                                    std::optional<Millis> measured={},std::optional<std::int64_t> boot={}){
        auto delta=std::chrono::duration_cast<Millis>(raw-lastRaw_).count();
        const auto wallDelta=(wall>=0&&wall<=maxWallMs&&lastWall_>=0&&lastWall_<=maxWallMs)?wall-lastWall_:0;
        auto elapsed=std::max<std::int64_t>({0,static_cast<std::int64_t>(delta),wallDelta});
        boot=validBootReading(boot);
        // On Android a consecutive monotonic boot pair includes deep sleep
        // without treating user/calendar changes as elapsed use. After a
        // missing or backwards sample use the existing fallback for just
        // this interval, then establish a new baseline (no double charge).
        if(boot&&lastBoot_&&*boot>=*lastBoot_)elapsed=*boot-*lastBoot_;
        lastBoot_=boot;
        gap_=Millis(std::clamp<std::int64_t>(measured?measured->count():elapsed,0,2*dayMs));
        logical_+=gap_;
        lastRaw_=raw;lastWall_=wall;
        return logical_;
    }
    Timer::Clock::time_point now()const{return logical_;}
    Millis lastGap()const{return gap_;}
};
struct Snapshot {
    int state=Timer::Idle;
    std::int64_t leftMs=0,limitSeconds=7200,wallMs=0;
    ClockMode clockMode=ClockMode::Session;
};
inline bool validSnapshot(const Snapshot& s){
    if(!validClockMode(s.clockMode)||s.state<Timer::Idle||s.state>Timer::Expired||s.limitSeconds<1||s.limitSeconds>86400
        ||s.leftMs<0||s.leftMs>dayMs||s.wallMs<1||s.wallMs>maxWallMs)return false;
    if(s.state==Timer::Running)return s.leftMs<=s.limitSeconds*1000;
    if(s.state==Timer::Locked)return s.leftMs<=60000;
    return s.leftMs==0;
}
inline Snapshot takeSnapshot(const Timer& timer,Timer::Clock::time_point now,std::int64_t wall,
                             ClockMode mode=ClockMode::Session){
    const auto ms=(timer.state==Timer::Running||timer.state==Timer::Locked)
        ?std::max<std::int64_t>(0,std::chrono::ceil<Millis>(timer.deadline-now).count()):0;
    return {int(timer.state),ms,timer.limit.count(),wall,mode};
}
inline std::string serializeSnapshot(const Snapshot& s){
    return std::string(s.clockMode==ClockMode::ActiveScreen?"4 A ":"3 ")+std::to_string(s.state)+" "+std::to_string(s.leftMs)+" "+
        std::to_string(s.limitSeconds)+" "+std::to_string(s.wallMs);
}
inline std::optional<Snapshot> parseSnapshot(std::string_view text){
    if(text.size()>96)return {};
    const auto mode=text.starts_with("4 A ")?ClockMode::ActiveScreen:ClockMode::Session;
    if(mode==ClockMode::ActiveScreen)text.remove_prefix(4);
    else if(text.starts_with("3 "))text.remove_prefix(2);
    else return {};
    std::array<std::int64_t,4> n{};
    for(std::size_t i=0;i<n.size();++i){
        const auto split=text.find(' ');
        if((i<3&&split==std::string_view::npos)||(i==3&&split!=std::string_view::npos))return {};
        const auto token=text.substr(0,split);
        if(token.empty()||(token.size()>1&&token.front()=='0'))return {};
        for(char c:token)if(c<'0'||c>'9')return {};
        auto r=std::from_chars(token.data(),token.data()+token.size(),n[i]);
        if(r.ec!=std::errc{}||r.ptr!=token.data()+token.size())return {};
        if(i<3)text.remove_prefix(split+1);
    }
    if(n[0]>Timer::Expired)return {};
    Snapshot s{static_cast<int>(n[0]),n[1],n[2],n[3],mode};
    return validSnapshot(s)?std::optional<Snapshot>(s):std::nullopt;
}
enum class RestoreResult { Restored, NewGrace, ExpiredDuringAbsence, ClockRollback, Invalid };
inline RestoreResult restoreSnapshot(Timer& timer,const Snapshot& s,Timer::Clock::time_point now,std::int64_t wall){
    if(!validSnapshot(s)||wall<1||wall>maxWallMs)return RestoreResult::Invalid;
    timer.limit=Timer::Seconds(s.limitSeconds);timer.warned=0;
    timer.state=static_cast<Timer::State>(s.state);timer.deadline=now;
    if(timer.state==Timer::Idle||timer.state==Timer::Expired)return RestoreResult::Restored;
    // A dead/stopped Android process has no trustworthy screen samples.
    // Preserve the last durable remaining active budget; do not infer use
    // from wall time. The grace interval still uses real elapsed time.
    if(s.clockMode==ClockMode::ActiveScreen&&timer.state==Timer::Running){
        if(s.leftMs==0){timer.lock(now);return RestoreResult::NewGrace;}
        timer.deadline=now+Millis(s.leftMs);return RestoreResult::Restored;
    }
    if(wall<s.wallMs){timer.state=Timer::Expired;return RestoreResult::ClockRollback;}
    const auto elapsed=wall-s.wallMs;
    if(elapsed>=s.leftMs){
        if(timer.state==Timer::Running){timer.lock(now);return RestoreResult::NewGrace;}
        timer.state=Timer::Expired;return RestoreResult::ExpiredDuringAbsence;
    }
    timer.deadline=now+Millis(s.leftMs-elapsed);
    return RestoreResult::Restored;
}
// После задержки во время уже начатого перерыва не выключать машину внезапно.
inline bool tickAfterGap(Timer& timer,Timer::Clock::time_point now,Millis gap){
    const auto before=timer.state;timer.tick(now);
    return before==Timer::Locked&&timer.state==Timer::Expired&&gap>Millis(5000);
}
}
