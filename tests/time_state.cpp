#include "../time_state.hpp"
#include "../session.hpp"
#include <cstdlib>
#include <iostream>
using namespace std::chrono_literals;
void require(bool v,const char* msg){if(!v){std::cerr<<"FAIL: "<<msg<<"\n";std::abort();}}
int main(){
    constexpr std::int64_t wall=1760000000000LL;
    const auto zero=Timer::Clock::time_point{};
    // Steady clock остановился во сне; календарное время продвинулось на 90 секунд.
    qpc::ElapsedClock clock(zero,wall);
    Timer timer;timer.start(clock.now(),120s);
    auto n=clock.advance(zero+10s,wall+10000);
    require(timer.remaining(n)==110,"ordinary elapsed");
    n=clock.advance(zero+10s,wall+100000);
    require(timer.remaining(n)==20,"suspend elapsed, steady stopped");
    n=clock.advance(zero+20s,wall-100000);
    require(timer.remaining(n)==10,"wall rollback does not increase time");
    n=clock.advance(zero+30s,wall-90000);
    require(!qpc::tickAfterGap(timer,n,clock.lastGap())&&timer.state==Timer::Locked&&timer.remaining(n)==60,"full grace after timeout");
    // A long sleep during the grace does not cause automatic immediate shutdown.
    auto old=n;
    n=clock.advance(zero+31s,wall+500000);
    require(n>old&&qpc::tickAfterGap(timer,n,clock.lastGap())&&timer.state==Timer::Expired,"suspend during grace");
    SessionController controller;controller.shutdownRequested=true;
    int powers=0,locks=0;
    controller.update(timer.state,true,[&]{++locks;},[&]{++powers;});
    require(locks==1&&powers==0,"no poweroff at resume");
    // Normal uninterrupted expiry still calls shutdown once when explicitly enabled.
    Timer normal;normal.start(zero,1s);normal.tick(zero+1s);
    require(!qpc::tickAfterGap(normal,zero+61s,200ms)&&normal.state==Timer::Expired,"ordinary expiry");
    controller.update(Timer::Running,true,[&]{++locks;},[&]{++powers;});
    controller.update(normal.state,true,[&]{++locks;},[&]{++powers;});
    controller.update(normal.state,true,[&]{++locks;},[&]{++powers;});
    require(powers==1,"one ordinary poweroff request");
    // Exact expiry / migration / restart tests.
    for(int i=1;i<=86400;++i){
        Timer a;a.start(zero,Timer::Seconds(i));
        const auto s=qpc::takeSnapshot(a,zero,wall);
        auto parsed=qpc::parseSnapshot(qpc::serializeSnapshot(s));
        require(parsed&&parsed->leftMs==i*1000LL,"roundtrip all limits");
        Timer b;
        require(qpc::restoreSnapshot(b,*parsed,zero,wall+i*1000LL-1)==qpc::RestoreResult::Restored,"1ms left");
        require(b.state==Timer::Running&&b.remaining(zero)==1,"not expired early");
        require(qpc::restoreSnapshot(b,*parsed,zero,wall+i*1000LL)==qpc::RestoreResult::NewGrace,"restart after expiry");
        require(b.state==Timer::Locked&&b.remaining(zero)==60,"new grace");
    }
    Timer b;
    const qpc::Snapshot s{Timer::Locked,60000,7200,wall};
    require(qpc::restoreSnapshot(b,s,zero,wall+20000)==qpc::RestoreResult::Restored&&b.remaining(zero)==40,"partial grace");
    require(qpc::restoreSnapshot(b,s,zero,wall+60000)==qpc::RestoreResult::ExpiredDuringAbsence&&b.state==Timer::Expired,"no restart loop");
    require(qpc::restoreSnapshot(b,s,zero,wall-1)==qpc::RestoreResult::ClockRollback&&b.state==Timer::Expired,"rollback on restart");
    for(auto bad:{"","3","4 1 1 1 1","4 B 1 1 1 1","4 A 1 1001 1 1","4 A 1 1 1 0","3 01 1 1 1","3 1 1001 1 1","3 2 60001 1 1","3 0 1 1 1","3 4 0 1 1","3 1 -1 1 1","3 1 1 1 0","3 1 1 1 9223372036854775808","3 1 1 1 1 ","3 1 1  1 1","3 1 1 1 +1"})
        require(!qpc::parseSnapshot(bad),"invalid snapshot rejected");
    auto raw=qpc::serializeSnapshot(s);
    for(std::size_t i=0;i<raw.size();++i){
        auto bad=raw;bad[i]='x';require(!qpc::parseSnapshot(bad),"malformed character");
    }
    std::cout<<"Sleep, wall rollback, grace, restart, 86400 snapshot roundtrips: PASS\n";
}
