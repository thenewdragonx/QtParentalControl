#include "../reminder_service.hpp"
#include <cstdlib>
#include <iostream>
using namespace std::chrono_literals;
using namespace qpc;
constexpr std::int64_t epoch=1767225600000LL;
auto raw(int s){return Timer::Clock::time_point{}+std::chrono::seconds(s);}
auto wall(int s){return epoch+1000LL*s;}
void check(bool b,const char* msg){if(!b){std::cerr<<msg<<'\n';std::exit(1);}}
struct Reminders:ReminderPort{
    int shown=0,cleared=0;
    void showBreak()override{++shown;}
    void clearBreak()override{++cleared;}
};
int main(){
    ReminderService s;Reminders r;
    Snapshot idle{Timer::Idle,0,7200,wall(0)};
    check(!s.begin(false)&&!s.tick(raw(0),wall(0),r)&&!s.state(wall(0)),"no automatic start");
    auto t=s.begin(true);check(t&&s.phase()==ServicePhase::WaitingForeground&&!s.begin(true),"single service start");
    check(!s.storageResult(*t,true,raw(0),wall(0),idle)&&!s.canAnnounce(*t),"no LAN before foreground and storage");
    check(s.foregroundResult(*t,false)&&s.phase()==ServicePhase::Faulted,"notification failure");
    check(!s.begin(true)&&!s.takeWrite(),"cleanup before retry");
    auto stop=s.requestStop(raw(0),wall(0));check(stop&&!stop->finalSnapshot&&s.stopped(stop->ticket),"failed start cleanup");
    auto old=*t;
    t=s.begin(true);check(t&&t->generation!=old.generation&&!s.foregroundResult(old,true),"stale foreground callback");
    check(s.foregroundResult(*t,true),"foreground ready");
    auto loading=s.ticket();
    check(s.storageResult(loading,false,raw(0),wall(0),idle)&&s.phase()==ServicePhase::Faulted,"vault failure no network");
    stop=s.requestStop(raw(0),wall(0));check(stop&&s.stopped(stop->ticket),"cleanup after vault failure");
    t=s.begin(true);check(t&&s.foregroundResult(*t,true),"start again");
    loading=s.ticket();stop=s.requestStop(raw(0),wall(0));
    check(stop&&!s.storageResult(loading,true,raw(0),wall(0),idle)&&s.stopped(stop->ticket),"stop during storage load");

    t=s.begin(true);check(t&&s.foregroundResult(*t,true),"missing snapshot case");
    check(s.storageResult(s.ticket(),true,raw(0),wall(0))&&s.phase()==ServicePhase::Faulted,"no listener without saved snapshot");
    stop=s.requestStop(raw(0),wall(0));check(stop&&s.stopped(stop->ticket),"missing snapshot cleanup");

    t=s.begin(true);check(t&&s.foregroundResult(*t,true),"ready foreground");
    check(s.storageResult(s.ticket(),true,raw(0),wall(0),idle)&&s.phase()==ServicePhase::StartingNetwork,"ready durable snapshot");
    auto firstNetwork=s.ticket();
    check(!s.command(firstNetwork,false,10,raw(0),wall(0),r)&&!s.canAnnounce(firstNetwork),"no commands while listener starting");
    check(s.networkResult(firstNetwork,false)&&s.phase()==ServicePhase::Offline,"listener failed");
    auto write=s.takeWrite();check(write.has_value(),"initial checkpoint independent of LAN");
    auto retry=s.retryNetwork();check(retry&&*retry!=firstNetwork&&!s.networkResult(firstNetwork,true),"stale network callback");
    check(s.completeWrite(write->generation,write->job.revision,true),"save ack across network retry");
    check(s.networkResult(*retry,true),"listener ready");
    auto online=s.ticket();check(s.canAnnounce(online)&&s.command(online,false,10,raw(0),wall(0),r),"START in online service");
    check(!s.command(online,false,0,raw(0),wall(0),r),"invalid command rejected");
    write=s.takeWrite();check(write.has_value(),"START checkpoint");
    check(s.networkLost(online)&&!s.canAnnounce(online)&&!s.command(online,true,0,raw(1),wall(1),r),"old listener cannot command");
    check(s.tick(raw(10),wall(10),r)&&r.shown==1&&s.state(wall(10))->state==Timer::Locked,"local expiry without LAN");
    check(s.tick(raw(70),wall(70),r)&&s.state(wall(70))->state==Timer::Expired&&r.shown==1,"offline grace expiry never repeats notification");
    check(s.completeWrite(write->generation,write->job.revision,false)&&s.writeState()==WriteState::Failed,"old failure still visible until newest saved");
    check(!s.takeWrite(),"retry waits briefly");
    check(s.tick(raw(71),wall(71),r),"offline retry tick");
    auto newest=s.takeWrite();check(newest&&newest->job.value.state==Timer::Expired,"latest snapshot coalesced");
    check(s.completeWrite(newest->generation,newest->job.revision,false)&&s.writeState()==WriteState::Failed,"storage failure reported");
    retry=s.retryNetwork();check(retry&&s.networkResult(*retry,true),"reconnect");
    online=s.ticket();check(s.command(online,false,300,raw(73),wall(73),r)&&r.cleared==1,"renewal clears reminder");
    auto pending=s.takeWrite();check(pending.has_value(),"new run checkpoint");
    stop=s.requestStop(raw(74),wall(74));check(stop&&stop->finalSnapshot&&stop->finalSnapshot->leftMs==299000,"stop captures final state");
    check(!s.command(online,true,0,raw(74),wall(74),r)&&!s.tick(raw(75),wall(75),r)&&!s.completeWrite(pending->generation,pending->job.revision,true),"stopping rejects commands and callbacks");
    auto final=*stop->finalSnapshot;check(s.stopped(stop->ticket),"cleanup");
    t=s.begin(true);check(t&&s.foregroundResult(*t,true)&&s.storageResult(s.ticket(),true,raw(82),wall(82),final),"restore after stop");
    check(s.state(wall(82))->leftMs==291000,"time elapsed during absence");
    auto fresh=s.takeWrite();check(fresh&&fresh->generation!=pending->generation,"new generation");
    check(!s.completeWrite(pending->generation,fresh->job.revision,true),"old-generation ack cannot commit reused revision");
    check(s.completeWrite(fresh->generation,fresh->job.revision,true),"new ack accepted");
    check(!s.stopped(stop->ticket),"old stop callback rejected");
    stop=s.requestStop(raw(83),wall(83));check(stop&&s.stopped(stop->ticket),"final cleanup");
    std::cout<<"reminder_service: foreground and vault gates, offline timer, failures, retry, stale tickets, stop/restart PASS\n";
}
