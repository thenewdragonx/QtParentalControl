#include "../android_cadence.hpp"
#include <cstdlib>
#include <iostream>
using namespace qpc;
using namespace std::chrono_literals;
constexpr std::int64_t epoch=1767225600000LL;
constexpr std::int64_t bootBase=100000;
auto raw(std::int64_t ms){return Timer::Clock::time_point{}+Millis(ms);}
auto wall(std::int64_t ms){return epoch+ms;}
void check(bool v,const char* msg){if(!v){std::cerr<<"FAIL: "<<msg<<'\n';std::exit(1);}}
void commit(ServerRuntime& r){auto job=r.takeWrite();check(job&&r.completeWrite(job->revision,true),"checkpoint committed");}
struct Reminder:ReminderPort{
    int shown=0,cleared=0;
    void showBreak()override{++shown;}
    void clearBreak()override{++cleared;}
};
int main(){
    // Android boot-clock intervals are independent of changes in UTC while
    // live, include deep sleep, and don't infer extra time when recovering
    // from a missing or invalid observation.
    ElapsedClock clock(raw(0),wall(0),bootBase);
    clock.advance(raw(500),wall(dayMs),{},bootBase+500);
    check(clock.lastGap()==500ms,"wall forward ignored with boot clock");
    clock.advance(raw(1000),wall(-dayMs),{},bootBase+1000);
    check(clock.lastGap()==500ms,"wall backward ignored with boot clock");
    clock.advance(raw(1000),wall(-dayMs+90000),{},bootBase+91000);
    check(clock.lastGap()==90s,"includes deep sleep even without raw progress");
    clock.advance(raw(1500),wall(-dayMs+90500),{},std::nullopt);
    check(clock.lastGap()==500ms,"missing boot fallback");
    clock.advance(raw(2000),wall(-dayMs+91000),{},bootBase+92000);
    check(clock.lastGap()==500ms,"gap on reestablish does not double charge");
    clock.advance(raw(2500),wall(-dayMs+91500),{},42);
    check(clock.lastGap()==500ms,"boot regression fallback");
    clock.advance(raw(3000),wall(dayMs),{},542);
    check(clock.lastGap()==500ms,"new baseline after regression");
    check(!validBootReading(0)&&!validBootReading(-1)&&!validBootReading(maxWallMs+1),"invalid readings rejected");

    ReminderService service;Reminder reminders;
    auto start=service.begin(true);check(start&&service.foregroundResult(*start,true),"begin");
    check(service.storageResult(service.ticket(),true,raw(0),wall(0),
        Snapshot{Timer::Idle,0,120,wall(0)},false,bootBase),"load");
    check(service.networkResult(service.ticket(),true),"network");
    auto online=service.ticket();
    check(service.command(online,false,120,raw(0),wall(0),reminders,{},bootBase),"start limit");
    check(service.tick(raw(1000),wall(1000),reminders,{},bootBase+1000),"normal tick");
    check(service.state(wall(1000))->leftMs==119000,"normal budget");
    check(service.tick(raw(1000),wall(-dayMs),reminders,{},bootBase+150000),"wake after limit");
    check(service.state(wall(-dayMs))->state==Timer::Locked&&service.state(wall(-dayMs))->leftMs==60000&&reminders.shown==1,"new grace after sleep");
    check(service.networkLost(online),"old listener lost");
    check(!service.command(online,false,300,raw(1000),wall(-dayMs),reminders,{},bootBase+150000),"old ticket rejected");
    check(service.tick(raw(1000),wall(dayMs),reminders,{},bootBase+175000),"offline grace after sleep");
    check(service.state(wall(dayMs))->leftMs==35000,"wall jump doesn't shorten grace");
    check(service.tick(raw(1000),wall(dayMs+1),reminders,{},bootBase+210000),"grace ends offline");
    check(service.state(wall(dayMs+1))->state==Timer::Expired&&reminders.shown==1,"one break");
    auto next=service.retryNetwork();check(next&&service.networkResult(*next,true),"new listener");
    check(service.command(service.ticket(),false,20,raw(1100),wall(dayMs+100),reminders,{},bootBase+210100),"new session");
    check(reminders.cleared==1,"new session clears reminder");
    auto stopped=service.requestStop(raw(1100),wall(dayMs+100),{},bootBase+215100);
    check(stopped&&stopped->finalSnapshot&&stopped->finalSnapshot->leftMs==15000,"stop captures boot elapsed");

    // Active screen still uses bounded observed screen intervals, not boot
    // time alone. On transition to grace the boot baseline is already fresh.
    ServerRuntime screen(RuntimeMode::Reminder,raw(0),wall(0),
        Snapshot{Timer::Running,1000,1,wall(0),ClockMode::ActiveScreen},false,bootBase);
    auto tickScreen=[&](int r,int b,int g,ScreenPresence p){
        screen.advance(raw(r),wall(r),ScreenSample{bootBase+b,g,p},bootBase+b);
        screen.checkpoint(wall(r));
    };
    tickScreen(0,0,1,ScreenPresence::Active);
    tickScreen(500,500,1,ScreenPresence::Active);
    check(screen.snapshot(wall(500)).leftMs==500,"active sample charged");
    tickScreen(500,90000,2,ScreenPresence::Inactive);
    check(screen.snapshot(wall(500)).leftMs==500,"sleep screen paused");
    tickScreen(600,90100,3,ScreenPresence::Active);
    tickScreen(1100,90600,3,ScreenPresence::Active);
    check(screen.timer().state==Timer::Locked&&screen.snapshot(wall(1100)).leftMs==60000,"active limit reached");
    screen.advance(raw(1100),wall(-dayMs),{},bootBase+120600);
    check(screen.snapshot(wall(-dayMs)).leftMs==30000,"grace uses boot clock and not previously skipped time");

    // Desktop still uses the existing raw/UTC combination, even if an
    // accidental boot value is supplied by a caller.
    ServerRuntime desktop(RuntimeMode::Desktop,raw(0),wall(0),{},false,bootBase);
    desktop.command(false,120);
    desktop.advance(raw(0),wall(90000),{},bootBase);
    check(desktop.snapshot(wall(90000)).leftMs==30000,"desktop clock unchanged");

    Snapshot idle{Timer::Idle,0,7200,wall(0)};
    Snapshot run{Timer::Running,7200000,7200,wall(0)};
    auto screenBudget=run;screenBudget.clockMode=ClockMode::ActiveScreen;
    auto expired=idle;expired.state=Timer::Expired;
    check(androidTickMs(ServicePhase::Loading,{},ScreenStatus::Unknown,{})==500,"startup prompt");
    check(androidTickMs(ServicePhase::Online,idle,ScreenStatus::Unknown,WriteState::Committed)==2000,"idle slow");
    check(androidTickMs(ServicePhase::Offline,expired,ScreenStatus::Unknown,WriteState::Failed)==1000,"fault retry");
    check(androidTickMs(ServicePhase::Online,run,ScreenStatus::Unknown,WriteState::Committed)==1000,"session cadence");
    check(androidTickMs(ServicePhase::Online,screenBudget,ScreenStatus::Counting,WriteState::Committed)==500,"active cadence");
    check(androidTickMs(ServicePhase::Online,screenBudget,ScreenStatus::Unknown,WriteState::Committed)==500,"unknown fast");
    check(androidTickMs(ServicePhase::Online,screenBudget,ScreenStatus::Paused,WriteState::Committed)==1500,"paused cadence");
    check(androidTickMs(ServicePhase::Online,screenBudget,ScreenStatus::Paused,WriteState::Failed)==500,"paused degraded retry");
    run.leftMs=3000;check(androidTickMs(ServicePhase::Online,run,ScreenStatus::Unknown,WriteState::Committed)==500,"near expiry fast");
    check(androidLanRetryMs(0)==3000&&androidLanRetryMs(3000)==6000&&androidLanRetryMs(6000)==12000
        &&androidLanRetryMs(12000)==12000,"bounded LAN probes");
    ResumeProbe probe;
    check(!probe.observe(0,bootBase)&&!probe.observe(2000,bootBase+2000),"initial probe");
    check(probe.observe(2000,bootBase+90000),"wake with raw frozen");
    check(!probe.observe(3000,bootBase+91000),"single wake notification");
    check(probe.observe(10000,std::nullopt),"raw stall fallback");
    check(!probe.observe(11000,bootBase+100000)&&probe.observe(12000,10),"boot baseline discontinuity");

    // Two-hour synthetic uninterrupted session: compare only offered writes
    // with instant successful completion, not measured I/O or battery life.
    auto countWrites=[](RuntimeMode mode){
        ServerRuntime runtime(mode,raw(0),wall(0),{},false,bootBase);
        runtime.command(false,7200);runtime.checkpoint(wall(0),true);commit(runtime);
        int writes=1;
        for(int ms=500;ms<=7200000;ms+=500){
            runtime.advance(raw(ms),wall(ms),{},bootBase+ms);
            runtime.checkpoint(wall(ms));
            if(auto job=runtime.takeWrite()){++writes;check(runtime.completeWrite(job->revision,true),"model commit");}
        }
        check(runtime.timer().state==Timer::Locked,"full session reached grace");
        return writes;
    };
    const auto oldRate=countWrites(RuntimeMode::Desktop),newRate=countWrites(RuntimeMode::Reminder);
    check(oldRate==7201&&newRate==1441,"5s periodic checkpoints, state always immediate");
    ServerRuntime saves(RuntimeMode::Reminder,raw(0),wall(0),{},false,bootBase);
    saves.command(false,30);saves.checkpoint(wall(0),true);commit(saves);
    saves.advance(raw(1000),wall(1000),{},bootBase+1000);
    check(!saves.checkpoint(wall(1000)),"no periodic write before threshold");
    saves.command(true,0);check(saves.checkpoint(wall(1000),true),"manual immediate lock");
    auto forced=saves.takeWrite();check(forced&&forced->value.state==Timer::Locked,"state has priority");
    check(saves.completeWrite(forced->revision,false,raw(1400)),"failure at actual callback time");
    saves.advance(raw(2000),wall(2000),{},bootBase+2000);saves.checkpoint(wall(2000));
    check(!saves.takeWrite(),"backoff from callback not last tick");
    saves.advance(raw(2400),wall(2400),{},bootBase+2400);saves.checkpoint(wall(2400));
    commit(saves);check(saves.writeState()==WriteState::Committed,"retry bypasses 5s threshold");
    auto final=saves.stop(raw(2700),wall(2700),{},bootBase+2700);
    check(final.leftMs==58300,"final precise remainder");
    std::cout<<"android_power: boot sleep/wall changes, wake/new tickets, cadence, retries, 2h writes "<<oldRate<<" -> "<<newRate<<" PASS\n";
}
