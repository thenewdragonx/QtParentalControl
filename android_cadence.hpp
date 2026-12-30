#pragma once
#include "reminder_service.hpp"

namespace qpc {
// Conservative local timer cadence, not an OS wake-up alarm.
// Keep active/unknown samples below the 2s acceptance threshold.
inline int androidTickMs(ServicePhase phase,const std::optional<Snapshot>& state,
                         ScreenStatus screen,std::optional<WriteState> storage){
    if(phase==ServicePhase::Stopped||phase==ServicePhase::WaitingForeground
        ||phase==ServicePhase::Loading||phase==ServicePhase::StartingNetwork)return 500;
    if(state){
        if(state->state==Timer::Running&&state->clockMode==ClockMode::ActiveScreen)
            return screen==ScreenStatus::Paused&&storage==WriteState::Committed?1500:500;
        if(state->state==Timer::Running||state->state==Timer::Locked)
            return state->leftMs<=3000?500:1000;
    }
    if(storage==WriteState::Failed||storage==WriteState::Pending)return 1000;
    return 2000;
}
// A network outage may be lengthy. Bound periodic probing without very slow
// recovery; recheck immediately following a detected suspend/stall.
inline int androidLanRetryMs(int previous){
    if(previous<=0)return 3000;
    if(previous<6000)return 6000;
    return 12000;
}
class ResumeProbe {
    std::optional<std::int64_t> previousRaw_,previousBoot_;
public:
    bool observe(std::int64_t rawMs,std::optional<std::int64_t> boot){
        boot=validBootReading(boot);
        bool gap=false;
        // Inputs come from QElapsedTimer and SystemClock, not wall time.
        if(rawMs>=0&&rawMs<=maxWallMs){
            if(previousRaw_)gap=rawMs<*previousRaw_||rawMs-*previousRaw_>5000;
            previousRaw_=rawMs;
        }else previousRaw_.reset();
        if(boot&&previousBoot_)
            gap=gap||*boot<*previousBoot_||*boot-*previousBoot_>5000;
        previousBoot_=boot;
        return gap;
    }
};
}
