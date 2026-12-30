#pragma once
#include "server_session.hpp"
#include "retry_backoff.hpp"
#include <optional>

namespace qpc {
enum class RuntimeMode { Desktop, Reminder };
// Only Android's periodic remainder writes are coalesced in 5s steps.
// Forced checkpoints, mode/state transitions, measurement transitions and
// failure retries always bypass this threshold. Desktop stays unchanged.
inline constexpr std::int64_t reminderCheckpointMs=5000;

// Android MVP communicates a break, never locks the OS, intercepts input or
// powers off the device. A reminder adapter cannot provide system actions.
struct ReminderPort {
    virtual ~ReminderPort()=default;
    virtual void showBreak()=0;
    virtual void clearBreak()=0;
};

// One owner event loop: time, commands, and the coalesced checkpoint stream.
// Network and storage adapters must serialize calls to this object.
class ServerRuntime final {
    const RuntimeMode mode_;
    ServerSession session_;
    LatestWrite<Snapshot> writes_;
    Snapshot lastOffered_;
    ScreenStatus lastScreenStatus_=ScreenStatus::Unknown;
    Timer::Clock::time_point raw_;
    RetryBackoff retry_;
    bool stopped_=false,invalidSnapshot_=false,degraded_=false;
    Snapshot final_{};
public:
    using WriteJob=LatestWrite<Snapshot>::Job;
    ServerRuntime(RuntimeMode mode,Timer::Clock::time_point raw,std::int64_t wall,
                  const std::optional<Snapshot>& previous={},bool damaged=false,std::optional<std::int64_t> boot={})
        :mode_(mode),session_(raw,wall,previous,damaged||(mode==RuntimeMode::Desktop&&previous&&previous->clockMode!=ClockMode::Session),
            mode==RuntimeMode::Reminder?boot:std::nullopt),
         lastOffered_(previous.value_or(session_.snapshot(wall))),raw_(raw){}
    ServerRuntime(const ServerRuntime&)=delete;
    ServerRuntime& operator=(const ServerRuntime&)=delete;
    RuntimeMode mode()const{return mode_;}
    bool stopped()const{return stopped_;}
    RestoreResult restored()const{return session_.restored();}
    const Timer& timer()const{return session_.timer();}
    Timer::Clock::time_point now()const{return session_.now();}
    ClockMode clockMode()const{return session_.clockMode();}
    ScreenStatus screenStatus()const{return session_.screenStatus();}
    bool canChangeClockMode()const{return !stopped_&&mode_==RuntimeMode::Reminder&&session_.canChangeClockMode();}
    bool setClockMode(ClockMode mode){return canChangeClockMode()&&session_.setClockMode(mode);}
    bool advance(Timer::Clock::time_point raw,std::int64_t wall,const std::optional<ScreenSample>& sample=noScreenSample,std::optional<std::int64_t> boot={}){
        if(stopped_)return false;
        raw_=std::max(raw_,raw);
        return session_.advance(raw,wall,sample,mode_==RuntimeMode::Reminder?boot:std::nullopt);
    }
    // The caller advances time before applying a command. Invalid values do
    // not modify the session. Wire authentication remains in CommandServer.
    bool command(bool lock,int seconds){
        if(stopped_)return false;
        if(lock){if(seconds!=0)return false;session_.lock();}
        else{if(seconds<1||seconds>86400)return false;session_.start(Timer::Seconds(seconds));}
        return true;
    }
    int warning(){return stopped_?0:session_.warning();}
    Snapshot snapshot(std::int64_t wall)const{return session_.snapshot(wall);}
    bool checkpoint(std::int64_t wall,bool force=false){
        if(stopped_)return false;
        const auto s=snapshot(wall);
        if(!validSnapshot(s)){invalidSnapshot_=true;return false;}
        force=force||invalidSnapshot_;invalidSnapshot_=false;
        // A failed stationary snapshot (Idle, Expired or paused screen)
        // must not wait for the next command to become eligible for saving.
        force=force||(degraded_&&!writes_.active()&&retry_.ready(raw_));
        const auto screenStatus=session_.screenStatus();
        // Save the exact latest observed remainder on pause/measurement
        // transitions, even if the UI's rounded second has not changed.
        const bool screenChanged=s.clockMode==ClockMode::ActiveScreen&&s.state==Timer::Running
            &&screenStatus!=lastScreenStatus_;
        const bool remainderChanged=mode_==RuntimeMode::Desktop?
            (s.leftMs+999)/1000!=(lastOffered_.leftMs+999)/1000:
            (lastOffered_.leftMs-s.leftMs>=reminderCheckpointMs||s.leftMs-lastOffered_.leftMs>=reminderCheckpointMs);
        const bool changed=screenChanged||s.clockMode!=lastOffered_.clockMode||s.state!=lastOffered_.state
            ||s.limitSeconds!=lastOffered_.limitSeconds||remainderChanged;
        if(!force&&!changed)return false;
        lastOffered_=s;lastScreenStatus_=screenStatus;writes_.offer(s);return true;
    }
    std::optional<WriteJob> takeWrite(){
        return stopped_||invalidSnapshot_||!retry_.ready(raw_)?std::nullopt:writes_.take();
    }
    bool completeWrite(std::uint64_t revision,bool ok,std::optional<Timer::Clock::time_point> completedAt={}){
        if(stopped_||!writes_.complete(revision,ok))return false;
        if(completedAt)raw_=std::max(raw_,*completedAt);
        if(!ok){degraded_=true;retry_.failed(raw_);}
        else {
            retry_.reset();
            // Older success cannot hide a fault while newer state is pending.
            if(writes_.state()==WriteState::Committed)degraded_=false;
        }
        return true;
    }
    WriteState writeState()const{return invalidSnapshot_||degraded_?WriteState::Failed:writes_.state();}
    bool dispatchDesktop(bool allowShutdown,ActionPort& actions){
        if(stopped_||mode_!=RuntimeMode::Desktop)return false;
        session_.dispatch(allowShutdown,writeState(),actions);return true;
    }
    bool dispatchReminder(ReminderPort& reminders){
        if(stopped_||mode_!=RuntimeMode::Reminder)return false;
        struct Adapter final:ActionPort {
            ReminderPort& port;
            explicit Adapter(ReminderPort& p):port(p){}
            void requestLock()override{port.showBreak();}
            void releaseRestriction()override{port.clearBreak();}
            void requestPoweroff()override{} // impossible even on a bad request
        } adapter(reminders);
        session_.dispatch(false,writeState(),adapter);return true;
    }
    // Stop is idempotent. Advance and capture final state without dispatching
    // actions. The storage adapter must drain accepted writes before this
    // final snapshot and may report a failure. Old completions are ignored.
    Snapshot stop(Timer::Clock::time_point raw,std::int64_t wall,const std::optional<ScreenSample>& sample=noScreenSample,std::optional<std::int64_t> boot={}){
        if(stopped_)return final_;
        session_.advance(raw,wall,sample,mode_==RuntimeMode::Reminder?boot:std::nullopt);final_=snapshot(wall);stopped_=true;return final_;
    }
};
}
