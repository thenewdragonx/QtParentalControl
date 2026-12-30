#include "../server_session.hpp"
#include <cstdlib>
#include <iostream>
namespace {
void check(bool ok,const char* msg){if(!ok){std::cerr<<msg<<'\n';std::exit(1);}}
struct Actions:qpc::ActionPort {
    int locks=0,power=0,releases=0;
    void requestLock()override{++locks;}
    void requestPoweroff()override{++power;}
    void releaseRestriction()override{++releases;}
};
using namespace std::chrono_literals;
using qpc::WriteState;
constexpr std::int64_t epoch=1767225600000LL;
struct Scenario {
    qpc::ServerSession session{Timer::Clock::time_point{},epoch};
    Actions actions;
    void advance(int s){session.advance(Timer::Clock::time_point{}+std::chrono::seconds(s),epoch+s*1000);}
    void tick(int s,WriteState w=WriteState::Committed,bool allow=true){advance(s);session.dispatch(allow,w,actions);}
    void expire(WriteState w,bool allow=true){
        session.start(1s);
        tick(1);
        check(session.timer().state==Timer::Locked&&actions.locks==1,"natural expiry enters grace");
        tick(61-1); // no expiration yet
        tick(61,w,allow);
        check(session.timer().state==Timer::Expired,"grace ended");
    }
};
}
int main(){
    {
        Scenario x;x.expire(WriteState::Pending);
        check(x.actions.power==0&&!x.session.powerDecided(),"wait for newest write");
        x.tick(62);x.tick(63);
        check(x.actions.power==1&&x.actions.locks==1,"one shutdown after commit");
    }
    {
        Scenario x;x.expire(WriteState::Pending);
        x.tick(62,WriteState::Failed);x.tick(63);
        check(x.actions.power==0&&x.session.powerDecided(),"failed write prevents delayed shutdown");
    }
    {
        Scenario x;x.expire(WriteState::Pending);
        x.tick(66);check(x.actions.power==0,"late write cannot shutdown");
    }
    {
        Scenario x;x.expire(WriteState::Pending);
        x.session.start(120s);x.tick(62);x.tick(63);
        check(x.actions.power==0&&x.actions.releases==1&&x.session.timer().state==Timer::Running,"START cancels pending poweroff and releases one restriction");
        x.session.lock();x.tick(64);x.session.lock();x.tick(65);
        check(x.actions.locks==2&&x.session.timer().remaining(x.session.now())==58,"manual LOCK does not extend grace");
    }
    {
        Scenario x;x.session.lock();x.tick(0);x.tick(60);
        check(x.actions.locks==1&&x.actions.power==0&&x.session.powerDecided(),"long sleep avoids surprise shutdown");
    }
    {
        Scenario x;x.expire(WriteState::Committed,false);x.tick(62);
        check(x.actions.power==0,"disabled shutdown never deferred");
    }
    {
        qpc::Snapshot old{Timer::Locked,1000,7200,epoch};
        qpc::ServerSession s(Timer::Clock::time_point{},epoch+2000,old);
        Actions a;s.dispatch(true,WriteState::Committed,a);
        check(s.restored()==qpc::RestoreResult::ExpiredDuringAbsence&&a.locks==1&&a.power==0,"restored expiry is safe");
    }
    {
        qpc::ServerSession s(Timer::Clock::time_point{},epoch,{},true);
        Actions a;s.dispatch(true,WriteState::Committed,a);
        check(s.restored()==qpc::RestoreResult::Invalid&&a.locks==1&&a.power==0,"damaged snapshot is safe");
    }
    {
        qpc::Snapshot old{Timer::Running,1000,7200,epoch};
        qpc::ServerSession s(Timer::Clock::time_point{},epoch+2000,old);
        check(s.restored()==qpc::RestoreResult::NewGrace&&s.timer().remaining(s.now())==60,"offline expiry creates fresh grace");
    }
    {
        Scenario x;x.session.start(7200s);x.tick(3600);
        check(x.session.timer().remaining(x.session.now())==3600,"timer advances independently of persistence");
        x.tick(7200,WriteState::Pending);check(x.actions.locks==1,"lock does not wait on storage");
        auto snap=x.session.snapshot(epoch+7200000);
        check(qpc::validSnapshot(snap)&&snap.state==Timer::Locked&&snap.leftMs==60000,"locked snapshot");
    }
    std::cout<<"server_session: all scenarios passed\n";
}
