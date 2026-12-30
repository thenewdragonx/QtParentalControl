#include "../server_runtime.hpp"
#include <iostream>
#include <cstdlib>
#include <string_view>
using namespace qpc;
using namespace std::chrono_literals;
constexpr std::int64_t epoch=1767225600000LL;
auto raw(int ms){return Timer::Clock::time_point{}+Millis(ms);}
auto wall(int ms){return epoch+ms;}
void check(bool yes,const char* msg){if(!yes){std::cerr<<msg<<'\n';std::exit(1);}}
struct Actions:ActionPort{
    int powers=0,locks=0,releases=0;
    void requestLock()override{++locks;}
    void requestPoweroff()override{++powers;}
    void releaseRestriction()override{++releases;}
};
auto take(ServerRuntime& r){auto x=r.takeWrite();check(x.has_value(),"job expected");return *x;}
void advance(ServerRuntime& r,int ms){r.advance(raw(ms),wall(ms));r.checkpoint(wall(ms));}
void fail(ServerRuntime& r){auto job=take(r);check(r.completeWrite(job.revision,false),"fail");}
void succeed(ServerRuntime& r){auto job=take(r);check(r.completeWrite(job.revision,true),"success");}
int main(){
    check(std::string_view(storageMarker(WriteState::Committed))=="storage-ok"
        &&std::string_view(storageMarker(WriteState::Pending))=="storage-pending"
        &&std::string_view(storageMarker(WriteState::Failed))=="storage-error","shared signed marker mapping");
    // Idle remains stationary. Retry intervals are monotonic, capped and
    // independent of calendar jumps; no additional in-flight work is allowed.
    ServerRuntime idle(RuntimeMode::Desktop,raw(0),wall(0));
    idle.checkpoint(wall(0),true);fail(idle);
    int ms=0,attempts=1;
    for(int interval:{1000,2000,4000,8000,16000,30000,30000,30000}){
        advance(idle,ms+interval-1);
        check(!idle.takeWrite()&&idle.writeState()==WriteState::Failed,"no early retry");
        ms+=interval;advance(idle,ms);auto job=take(idle);
        check(job.value.wallMs==wall(ms)&&job.value.state==Timer::Idle&&!idle.takeWrite(),"fresh stationary retry bounded");
        check(!idle.completeWrite(job.revision+1,true),"forged/stale callback");
        check(idle.completeWrite(job.revision,false),"repeated fail");++attempts;
    }
    check(attempts==9,"attempt count");
    idle.advance(raw(ms),wall(ms)+dayMs);idle.checkpoint(wall(ms)+dayMs);
    check(!idle.takeWrite(),"calendar jump cannot bypass backoff");
    ms+=30000;advance(idle,ms);succeed(idle);check(idle.writeState()==WriteState::Committed,"healthy after latest success");
    idle.checkpoint(wall(ms),true);fail(idle);advance(idle,ms+999);check(!idle.takeWrite(),"reset delay");
    advance(idle,ms+1000);succeed(idle);
    // New commands/ticks during failure coalesce and never replay an old job.
    ServerRuntime running(RuntimeMode::Desktop,raw(0),wall(0));
    running.command(false,30);running.checkpoint(wall(0),true);auto old=take(running);
    advance(running,500);running.command(false,50);running.checkpoint(wall(500),true);
    check(running.completeWrite(old.revision,false)&&running.writeState()==WriteState::Failed,"actual older failure visible");
    advance(running,1499);check(!running.takeWrite(),"coalesced command waits");
    advance(running,1500);auto latest=take(running);
    check(latest.value.limitSeconds==50&&latest.value.leftMs==49000,"newest value, not failed command");
    running.command(false,4);running.checkpoint(wall(1500),true);
    check(running.completeWrite(latest.revision,true)&&running.writeState()==WriteState::Failed,"earlier success not current recovery");
    succeed(running);check(running.writeState()==WriteState::Committed,"latest success");
    // Storage failure at expiry permanently suppresses that poweroff.
    Actions actions;ServerRuntime expiry(RuntimeMode::Desktop,raw(0),wall(0));
    expiry.command(true,0);expiry.checkpoint(wall(0),true);succeed(expiry);
    // Ticks near expiry avoid the independent long-gap suppression.
    advance(expiry,59000);succeed(expiry);
    advance(expiry,60000);fail(expiry);expiry.dispatchDesktop(true,actions);
    check(actions.powers==0&&actions.locks==1,"failed expiry safe");
    advance(expiry,61000);succeed(expiry);expiry.dispatchDesktop(true,actions);
    check(actions.powers==0&&expiry.writeState()==WriteState::Committed,"no late shutdown after recovery");
    // Paused screen has no rounded time changes; use same retry logic.
    Snapshot snap{Timer::Running,12345,20,wall(0),ClockMode::ActiveScreen};
    ServerRuntime screen(RuntimeMode::Reminder,raw(0),wall(0),snap);
    screen.advance(raw(0),wall(0),ScreenSample{0,1,ScreenPresence::Inactive});screen.checkpoint(wall(0),true);fail(screen);
    screen.advance(raw(1000),wall(1000),ScreenSample{1000,1,ScreenPresence::Inactive});screen.checkpoint(wall(1000));
    auto paused=take(screen);check(paused.value.leftMs==12345&&paused.value.clockMode==ClockMode::ActiveScreen,"paused retry exact budget");
    screen.completeWrite(paused.revision,true);
    auto final=screen.stop(raw(2000),wall(2000));check(final.leftMs==12345&&!screen.takeWrite(),"stop cancels retry");
    std::cout<<"recovery: stationary retry, backoff cap, wall jump, coalescing, expired safety, paused screen PASS\n";
}
