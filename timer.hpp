#pragma once
#include <chrono>
#include <algorithm>
// Независимый от календарных часов автомат состояний.
struct Timer {
 using Clock=std::chrono::steady_clock;
 using Seconds=std::chrono::seconds;
 enum State { Idle, Running, Locked, Expired } state=Idle;
 Clock::time_point deadline{};
 Seconds limit{7200};
 // Маска уже показанных предупреждений текущего сеанса.
 unsigned warned=0;
 int warning(Clock::time_point now){
  if(state!=Running)return 0;
  const auto left=remaining(now);
  if(left<=0)return 0;
  int result=0;
  for(int i=0;i<3;++i){const int threshold= i==0?600:i==1?300:60;
   if(left<=threshold && !(warned & (1u<<i))){warned|=1u<<i;result=threshold;}
  }
  return result;
 }
 void start(Clock::time_point now, Seconds duration){limit=std::clamp(duration,Seconds(1),Seconds(86400)); deadline=now+limit;state=Running;warned=0;}
 void lock(Clock::time_point now){if(state!=Locked && state!=Expired){state=Locked;deadline=now+Seconds(60);}}
 void tick(Clock::time_point now){if(state==Running && now>=deadline)lock(now);else if(state==Locked && now>=deadline)state=Expired;}
 bool restore(Clock::time_point now, int savedState, long long left, long long savedLimit){
  if(savedState<Idle||savedState>Expired||savedLimit<1||savedLimit>86400||left<0||left>86400||(savedState==Locked&&left>60)||(savedState==Running&&left>savedLimit)||((savedState==Idle||savedState==Expired)&&left!=0))return false;
  warned=0;state=static_cast<State>(savedState);limit=Seconds(savedLimit);deadline=now+Seconds(left);return true;
 }
 long long remaining(Clock::time_point now) const {return state==Running||state==Locked?std::max(0LL,(long long)std::chrono::ceil<Seconds>(deadline-now).count()):0;}
};
