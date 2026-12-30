#pragma once
// Однократная блокировка и выключение в пределах одного сеанса.
#include "timer.hpp"
namespace qpc {
struct ActionPort {
 virtual ~ActionPort()=default;
 virtual void requestLock()=0;
 virtual void requestPoweroff()=0;
 // Desktop leaves system authentication intact; Android may release only its own policy.
 virtual void releaseRestriction(){}
};
}
struct SessionController {
 bool lockRequested=false, shutdownRequested=false;
 template<class Lock,class Shutdown> void update(Timer::State state,bool enabled,Lock lock,Shutdown shutdown){
  if(state==Timer::Idle||state==Timer::Running){lockRequested=false;shutdownRequested=false;return;}
  if(!lockRequested){lockRequested=true;lock();}
  if(state==Timer::Expired&&!shutdownRequested){shutdownRequested=true;if(enabled)shutdown();}
 }
 void update(Timer::State state,bool enabled,qpc::ActionPort& actions){
  update(state,enabled,[&]{actions.requestLock();},[&]{actions.requestPoweroff();});
 }
};
