#include "../reminder_service.hpp"
#include "../screen_time.hpp"
#include <cstdlib>
#include <iostream>
#include <random>
using namespace qpc;
using namespace std::chrono_literals;
#define CHECK(x) do{if(!(x)){std::cerr<<"FAIL "<<__LINE__<<": "<<#x<<'\n';std::abort();}}while(false)
constexpr std::int64_t epoch=1767225600000LL;
auto raw(std::int64_t ms){return Timer::Clock::time_point{}+Millis(ms);}
auto sample(std::int64_t ms,std::int64_t g=1,ScreenPresence p=ScreenPresence::Active){return ScreenSample{ms,g,p};}
struct Reminder:ReminderPort{
    int shows=0,clears=0;
    void showBreak()override{++shows;}
    void clearBreak()override{++clears;}
};
int main(){
    CHECK(parseScreenSample("0 1 2")->presence==ScreenPresence::Active);
    CHECK(parseScreenSample("1234 31 0")->generation==31);
    for(auto bad:{"","0 0 2","-1 1 2","1 -1 2","01 1 2","0 01 2","0 1 3","0 1 -1","0 1 02",
        "0 1 2 "," 0 1 2","0  1 2","0 1 2\n","9223372036854775808 1 2","1 9223372036854775808 2"})
        CHECK(!parseScreenSample(bad));
    ActiveScreenMeter m;
    CHECK(m.observe(sample(1000))==0&&m.status()==ScreenStatus::Unknown);
    CHECK(m.observe(sample(1500))==500&&m.status()==ScreenStatus::Counting);
    CHECK(m.observe(sample(2000,2))==0&&m.status()==ScreenStatus::Unknown);
    CHECK(m.observe(sample(2500,2))==500);
    CHECK(m.observe(sample(3000,3,ScreenPresence::Inactive))==0&&m.status()==ScreenStatus::Paused);
    CHECK(m.observe(sample(3600000,4))==0);
    CHECK(m.observe(sample(3600500,4))==500);
    CHECK(m.observe(sample(3602501,4))==0&&m.status()==ScreenStatus::Unknown);
    CHECK(m.observe(sample(3603001,4))==500);
    CHECK(m.observe(std::nullopt)==0&&m.status()==ScreenStatus::Unknown);
    CHECK(m.observe(sample(3603501,4))==0);
    CHECK(m.observe(sample(1,1))==0&&m.observe(sample(501,1))==500);
    CHECK(m.observe(sample(2501,1))==2000);
    CHECK(m.observe(sample(4502,1))==0);
    CHECK(m.observe(sample(4502,1,ScreenPresence::Unknown))==0);
    CHECK(m.observe(sample(4502,1))==0);
    // Model a 2h session: only observed primary-screen active time counts.
    ServerSession s(raw(0),epoch);
    CHECK(s.setClockMode(ClockMode::ActiveScreen));s.start(10s);
    CHECK(!s.setClockMode(ClockMode::Session));
    s.advance(raw(0),epoch,sample(100));
    s.advance(raw(500),epoch+500,sample(600));
    CHECK(s.snapshot(epoch+500).leftMs==9500);
    s.advance(raw(1000),epoch+1000,sample(1100,2,ScreenPresence::Inactive));
    s.advance(raw(1100),epoch+3600000,sample(3600100,2,ScreenPresence::Inactive));
    CHECK(s.snapshot(epoch+3600000).leftMs==9500&&s.screenStatus()==ScreenStatus::Paused);
    s.advance(raw(1200),epoch+3600100,sample(3600200,3));
    s.advance(raw(1700),epoch+3600600,sample(3600700,3));
    CHECK(s.snapshot(epoch+3600600).leftMs==9000);
    // Forward/backward wall jumps do not alter observed active time.
    s.advance(raw(2200),epoch+86400000,sample(3601200,3));
    s.advance(raw(2700),epoch-1000,sample(3601700,3));
    CHECK(s.snapshot(epoch-1000).leftMs==8000);
    s.advance(raw(10000),epoch+90000000,sample(3609000,3)); // process delay
    CHECK(s.snapshot(epoch+90000000).leftMs==8000);
    for(int i=1;i<=16;i++)s.advance(raw(10000+500*i),epoch+90000000+500*i,sample(3609000+500*i,3));
    CHECK(s.timer().state==Timer::Locked&&s.snapshot(epoch+90008000).leftMs==60000);
    CHECK(!s.setClockMode(ClockMode::Session));
    s.advance(raw(18000),epoch+90038000,sample(3638000,4,ScreenPresence::Inactive));
    CHECK(s.snapshot(epoch+90038000).leftMs==30000); // real grace, even off
    s.advance(raw(18001),epoch+90068000,std::nullopt);
    CHECK(s.timer().state==Timer::Expired&&s.setClockMode(ClockMode::Session));
    // All allowed limits round-trip active mode with precise remaining budget.
    for(int i=1;i<=86400;++i){
        Snapshot snap{Timer::Running,1000LL*i,i,epoch,ClockMode::ActiveScreen};
        auto bytes=serializeSnapshot(snap);
        CHECK(bytes.starts_with("4 A "));
        auto parsed=parseSnapshot(bytes);
        CHECK(parsed&&parsed->clockMode==ClockMode::ActiveScreen&&parsed->leftMs==snap.leftMs);
        Timer t;
        CHECK(restoreSnapshot(t,*parsed,raw(0),epoch+dayMs)==RestoreResult::Restored&&t.remaining(raw(0))==i);
    }
    Snapshot budget{Timer::Running,1234,10,epoch,ClockMode::ActiveScreen};
    ServerSession recovered(raw(10),epoch+dayMs,budget);
    CHECK(recovered.clockMode()==ClockMode::ActiveScreen&&recovered.snapshot(epoch+dayMs).leftMs==1234);
    ServerSession rollback(raw(10),epoch-100,budget);
    CHECK(rollback.snapshot(epoch-100).leftMs==1234);
    Snapshot grace{Timer::Locked,60000,10,epoch,ClockMode::ActiveScreen};
    ServerSession respawned(raw(0),epoch+30000,grace);
    CHECK(respawned.timer().state==Timer::Locked&&respawned.snapshot(epoch+30000).leftMs==30000);
    ServerSession expired(raw(0),epoch+60000,grace);
    CHECK(expired.timer().state==Timer::Expired);
    Snapshot classic{Timer::Running,4000,4,epoch};
    CHECK(serializeSnapshot(classic)=="3 1 4000 4 "+std::to_string(epoch));
    CHECK(parseSnapshot(serializeSnapshot(classic))->clockMode==ClockMode::Session);
    ServerRuntime desktop(RuntimeMode::Desktop,raw(0),epoch,budget);
    CHECK(desktop.timer().state==Timer::Expired&&!desktop.setClockMode(ClockMode::ActiveScreen));
    // Lifecycle, durable checkpoint, network independence and stop while screen paused.
    ReminderService service;Reminder reminders;
    auto ready=service.begin(true);CHECK(ready&&service.foregroundResult(*ready,true));
    CHECK(service.storageResult(service.ticket(),true,raw(0),epoch,Snapshot{Timer::Idle,0,120,epoch}));
    CHECK(service.setClockMode(ClockMode::ActiveScreen,epoch));
    auto write=service.takeWrite();CHECK(write&&write->job.value.clockMode==ClockMode::ActiveScreen);
    CHECK(service.completeWrite(write->generation,write->job.revision,true)&&service.writeState()==WriteState::Committed);
    CHECK(service.networkResult(service.ticket(),true));
    auto online=service.ticket();
    CHECK(service.command(online,false,1,raw(0),epoch,reminders,sample(0)));
    CHECK(!service.setClockMode(ClockMode::Session,epoch));
    CHECK(service.tick(raw(0),epoch,reminders,sample(0)));
    CHECK(service.tick(raw(500),epoch+500,reminders,sample(500)));
    CHECK(service.networkLost(online));
    CHECK(service.tick(raw(1000),epoch+1000,reminders,sample(1000,2,ScreenPresence::Inactive)));
    CHECK(service.tick(raw(1000),epoch+50000,reminders,sample(50000,2,ScreenPresence::Inactive)));
    CHECK(reminders.shows==0&&service.state(epoch+50000)->leftMs==500);
    CHECK(service.tick(raw(1100),epoch+50100,reminders,sample(50100,3)));
    CHECK(service.tick(raw(1600),epoch+50600,reminders,sample(50600,3)));
    CHECK(reminders.shows==1&&service.state(epoch+50600)->state==Timer::Locked);
    auto stopped=service.requestStop(raw(1600),epoch+60600,sample(60600,4,ScreenPresence::Inactive));
    CHECK(stopped&&stopped->finalSnapshot&&stopped->finalSnapshot->clockMode==ClockMode::ActiveScreen&&stopped->finalSnapshot->leftMs==50000);
    CHECK(service.stopped(stopped->ticket));
    // Persist precise budget on counting -> pause, even within one second.
    ServerRuntime precise(RuntimeMode::Reminder,raw(0),epoch);
    CHECK(precise.setClockMode(ClockMode::ActiveScreen)&&precise.command(false,10));
    CHECK(precise.checkpoint(epoch,true));
    auto a=precise.takeWrite();CHECK(a&&precise.completeWrite(a->revision,true));
    precise.advance(raw(0),epoch,sample(0));
    CHECK(!precise.checkpoint(epoch));
    precise.advance(raw(200),epoch+200,sample(200));
    CHECK(precise.checkpoint(epoch+200));
    a=precise.takeWrite();CHECK(a&&a->value.leftMs==9800&&precise.completeWrite(a->revision,true));
    precise.advance(raw(400),epoch+400,sample(400));
    CHECK(!precise.checkpoint(epoch+400)); // same rounded second
    precise.advance(raw(500),epoch+500,sample(500,2,ScreenPresence::Inactive));
    CHECK(precise.checkpoint(epoch+500));
    a=precise.takeWrite();CHECK(a&&a->value.leftMs==9600&&a->value.clockMode==ClockMode::ActiveScreen);
    // Randomized meter invariant: charges no more than valid adjacent gap.
    std::mt19937_64 rng(7202);ActiveScreenMeter random;
    std::int64_t ms=0,g=1,total=0,expected=0;std::optional<ScreenSample> prev;
    for(int i=0;i<100000;++i){
        ms+=rng()%3000;if(rng()%7==0)++g;
        std::optional<ScreenSample> next;
        if(rng()%13!=0)next=sample(ms,g,static_cast<ScreenPresence>(rng()%3));
        if(next&&prev&&next->presence==ScreenPresence::Active&&prev->presence==ScreenPresence::Active
            &&next->generation==prev->generation&&next->bootMs-prev->bootMs<=maxScreenGapMs)
            expected+=next->bootMs-prev->bootMs;
        total+=random.observe(next);prev=next;
    }
    CHECK(total==expected);
    std::cout<<"screen_time: 86400 active snapshot roundtrips, 100000 sample transitions, mode/grace/restart/offline PASS\n";
}
