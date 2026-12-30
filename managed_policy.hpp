#pragma once
#include "timer.hpp"

namespace qpc {
// This state is intentionally not persisted. After a process restart,
// the adapter releases its previous suspension journal and waits for a
// fresh authenticated parent command, not merely a restored expired timer.
enum class ManagedState { Reminder, Waiting, Ready, Applied, Fault };
struct ManagedPort {
    virtual ~ManagedPort()=default;
    virtual bool apply(bool restricted)=0;
    virtual bool check(bool restricted)=0;
    virtual bool end()=0;
};
class ManagedPolicy {
    ManagedState state_=ManagedState::Reminder;
    bool begun_=false,ended_=false;
public:
    ManagedState state()const{return state_;}
    bool begun()const{return begun_&&!ended_;}
    bool configured()const{return state_!=ManagedState::Reminder;}
    void begin(int result){
        if(begun_||ended_)return;
        begun_=true;
        state_=result==0?ManagedState::Reminder:result==1?ManagedState::Waiting:ManagedState::Fault;
    }
    // Successful QPC5 authentication and a valid timer command are required.
    // A restored Locked/Expired snapshot alone cannot reapply suspension.
    bool reconcile(int timerState,bool explicitCommand,ManagedPort& port){
        if(!begun())return false;
        if(state_==ManagedState::Reminder)return true;
        if(state_==ManagedState::Fault){
            // An authenticated START can still attempt release; the fault
            // remains latched until a local restart/recovery.
            if(explicitCommand&&timerState==Timer::Running)port.apply(false);
            return false;
        }
        if(state_==ManagedState::Waiting){
            if(!explicitCommand)return true;
            state_=ManagedState::Ready;
        }
        const bool want=timerState==Timer::Locked||timerState==Timer::Expired;
        if(want==(state_==ManagedState::Applied))return true;
        if(!port.apply(want)){state_=ManagedState::Fault;return false;}
        state_=want?ManagedState::Applied:ManagedState::Ready;return true;
    }
    bool verify(ManagedPort& port){
        if(!begun())return false;
        if(state_==ManagedState::Reminder)return true;
        if(state_==ManagedState::Fault)return false;
        if(port.check(state_==ManagedState::Applied))return true;
        state_=ManagedState::Fault;return false;
    }
    bool stop(ManagedPort& port){
        if(ended_)return state_!=ManagedState::Fault;
        ended_=true;
        if(!begun_)return true;
        const bool ok=port.end();
        state_=ok?ManagedState::Reminder:ManagedState::Fault;return ok;
    }
};
}
