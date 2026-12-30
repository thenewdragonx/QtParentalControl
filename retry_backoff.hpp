#pragma once
#include <chrono>
#include <algorithm>

namespace qpc {
// Elapsed time of the owning loop, independent of calendar clock changes.
// No busy loop: 1, 2, 4, 8, 16, 30 seconds, then 30 seconds.
class RetryBackoff {
    using Clock=std::chrono::steady_clock;
    Clock::time_point failure_{};
    std::chrono::seconds wait_{0};
public:
    void failed(Clock::time_point raw){
        failure_=raw;
        wait_=wait_.count()==0?std::chrono::seconds(1):std::min(wait_*2,std::chrono::seconds(30));
    }
    void reset(){wait_=std::chrono::seconds(0);}
    bool ready(Clock::time_point raw)const{return wait_.count()==0||(raw>=failure_&&raw-failure_>=wait_);}
    std::chrono::seconds delay()const{return wait_;}
};
}
