#pragma once
#include "time_state.hpp"
#include "session.hpp"
#include "write_queue.hpp"

namespace qpc {
// Platform-independent runtime. One owning event loop; adapters supply time,
// persistence acknowledgements and approved system operations.
class ServerSession {
    Timer timer_;
    ElapsedClock clock_;
    ClockMode clockMode_=ClockMode::Session;
    ActiveScreenMeter screen_;
    bool lockedAction_=false,powerDecided_=false,skipPower_=false,releasePending_=false;
    Timer::Clock::time_point expiredAt_{};
    RestoreResult restored_=RestoreResult::Restored;
public:
    ServerSession(Timer::Clock::time_point raw,std::int64_t wall,
                  const std::optional<Snapshot>& previous={},bool damaged=false,std::optional<std::int64_t> boot={})
        :clock_(raw,wall,boot){
        if(damaged){timer_.state=Timer::Expired;restored_=RestoreResult::Invalid;}
        else if(previous){
            if(validSnapshot(*previous))clockMode_=previous->clockMode;
            restored_=restoreSnapshot(timer_,*previous,clock_.now(),wall);
            if(restored_==RestoreResult::Invalid)timer_.state=Timer::Expired;
        }
        if(timer_.state==Timer::Expired){skipPower_=true;expiredAt_=clock_.now();}
    }
    RestoreResult restored()const{return restored_;}
    const Timer& timer()const{return timer_;}
    Timer::Clock::time_point now()const{return clock_.now();}
    ClockMode clockMode()const{return clockMode_;}
    ScreenStatus screenStatus()const{return screen_.status();}
    bool canChangeClockMode()const{return timer_.state==Timer::Idle||timer_.state==Timer::Expired;}
    bool setClockMode(ClockMode mode){
        if(!validClockMode(mode)||!canChangeClockMode())return false;
        clockMode_=mode;screen_.reset();return true;
    }
    bool advance(Timer::Clock::time_point raw,std::int64_t wall,
                 const std::optional<ScreenSample>& sample=noScreenSample,std::optional<std::int64_t> boot={}){
        std::optional<Millis> measured;
        if(clockMode_==ClockMode::ActiveScreen&&timer_.state==Timer::Running)
            measured=Millis(screen_.observe(sample));
        else screen_.reset();
        auto n=clock_.advance(raw,wall,measured,boot);
        const auto before=timer_.state;
        const bool delayed=tickAfterGap(timer_,n,clock_.lastGap());
        if(before!=Timer::Expired&&timer_.state==Timer::Expired)expiredAt_=n;
        if(delayed)skipPower_=true;
        return delayed;
    }
    void start(Timer::Seconds duration){
        if(timer_.state==Timer::Locked||timer_.state==Timer::Expired)releasePending_=true;
        screen_.reset();timer_.start(clock_.now(),duration);lockedAction_=false;powerDecided_=false;skipPower_=false;
    }
    void lock(){screen_.reset();timer_.lock(clock_.now());}
    int warning(){return timer_.warning(clock_.now());}
    Snapshot snapshot(std::int64_t wall)const{return takeSnapshot(timer_,clock_.now(),wall,clockMode_);}
    // At expiry, wait briefly for durable acknowledgement, never execute an
    // old pending shutdown after a renewed session, failure or long delay.
    void dispatch(bool allowPoweroff,WriteState saved,ActionPort& actions){
        if(releasePending_){releasePending_=false;actions.releaseRestriction();}
        if(timer_.state==Timer::Idle||timer_.state==Timer::Running)return;
        if(!lockedAction_){lockedAction_=true;actions.requestLock();}
        if(timer_.state!=Timer::Expired||powerDecided_)return;
        if(skipPower_||!allowPoweroff||saved==WriteState::Failed||clock_.now()-expiredAt_>=std::chrono::seconds(5)){
            powerDecided_=true;return;
        }
        if(saved==WriteState::Committed){powerDecided_=true;actions.requestPoweroff();}
    }
    bool powerDecided()const{return powerDecided_;}
};
}
