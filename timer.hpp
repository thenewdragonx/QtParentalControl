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
 void start(Clock::time_point now, Seconds duration){limit=duration; deadline=now+duration;state=Running;}
 void lock(Clock::time_point now){if(state!=Locked && state!=Expired){state=Locked;deadline=now+Seconds(60);}}
 void tick(Clock::time_point now){if(state==Running && now>=deadline)lock(now);else if(state==Locked && now>=deadline)state=Expired;}
 long long remaining(Clock::time_point now) const {return state==Running||state==Locked?std::max(0LL,(long long)std::chrono::ceil<Seconds>(deadline-now).count()):0;}
};
