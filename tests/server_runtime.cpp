#include "../server_runtime.hpp"
#include <cstdlib>
#include <iostream>
using namespace std::chrono_literals;
using namespace qpc;
constexpr std::int64_t epoch=1767225600000LL;
auto raw(int s){return Timer::Clock::time_point{}+std::chrono::seconds(s);}
auto wall(int s){return epoch+1000LL*s;}
void check(bool b,const char* msg){if(!b){std::cerr<<msg<<'\n';std::exit(1);}}
struct Actions:ActionPort{
    int locks=0,powers=0,releases=0;
    void requestLock()override{++locks;}
    void requestPoweroff()override{++powers;}
    void releaseRestriction()override{++releases;}
};
struct Reminders:ReminderPort{
    int shown=0,cleared=0;
    void showBreak()override{++shown;}
    void clearBreak()override{++cleared;}
};
void commit(ServerRuntime& r){auto job=r.takeWrite();check(job&&r.completeWrite(job->revision,true),"commit");}
int main(){
    ServerRuntime desktop(RuntimeMode::Desktop,raw(0),wall(0));
    Actions a;Reminders reminders;
    check(!desktop.dispatchReminder(reminders),"desktop cannot take reminder port");
    check(!desktop.command(false,0)&&!desktop.command(true,7)&&!desktop.command(false,86401),"command validation");
    check(desktop.command(false,2)&&desktop.checkpoint(wall(0),true),"start checkpoint");
    auto first=desktop.takeWrite();check(first&&first->value.state==Timer::Running,"first snapshot");
    desktop.advance(raw(1),wall(1));desktop.checkpoint(wall(1));
    desktop.advance(raw(2),wall(2));desktop.checkpoint(wall(2));desktop.dispatchDesktop(true,a);
    check(a.locks==1&&!desktop.takeWrite(),"lock without waiting, bounded write");
    check(desktop.completeWrite(first->revision,true)&&desktop.writeState()==WriteState::Pending,"old commit cannot clear newer");
    auto latest=desktop.takeWrite();check(latest&&latest->value.state==Timer::Locked&&latest->value.leftMs==60000,"latest snapshot");
    check(desktop.completeWrite(latest->revision,true),"lock committed");
    desktop.advance(raw(61),wall(61));desktop.checkpoint(wall(61));commit(desktop);
    desktop.advance(raw(62),wall(62));desktop.checkpoint(wall(62));desktop.dispatchDesktop(true,a);
    check(a.powers==0&&desktop.writeState()==WriteState::Pending,"expiry waits on current snapshot");
    commit(desktop);desktop.dispatchDesktop(true,a);desktop.dispatchDesktop(true,a);
    check(a.powers==1,"only one poweroff");
    check(desktop.command(false,10),"new session");desktop.checkpoint(wall(62),true);desktop.dispatchDesktop(true,a);
    check(a.releases==1,"renewal release");
    auto pending=desktop.takeWrite();check(pending.has_value(),"pending before stop");
    auto final=desktop.stop(raw(65),wall(65));
    check(final.state==Timer::Running&&final.leftMs==7000&&desktop.stopped(),"stop preserves time");
    check(!desktop.command(true,0)&&!desktop.checkpoint(wall(66),true)&&!desktop.takeWrite()
        &&!desktop.completeWrite(pending->revision,true)&&!desktop.dispatchDesktop(true,a),"stopped runtime inert");
    check(desktop.stop(raw(99),wall(99)).wallMs==final.wallMs,"idempotent stop");

    ServerRuntime badClock(RuntimeMode::Desktop,raw(0),wall(0));Actions b;
    badClock.command(true,0);badClock.checkpoint(wall(0),true);commit(badClock);
    badClock.advance(raw(59),wall(59));badClock.checkpoint(wall(59));commit(badClock);
    badClock.advance(raw(60),0);check(!badClock.checkpoint(0)&&badClock.writeState()==WriteState::Failed,"invalid clock cannot mark expiry committed");
    badClock.dispatchDesktop(true,b);check(b.powers==0,"invalid snapshot suppresses shutdown");
    check(badClock.checkpoint(wall(60)),"retry valid snapshot");commit(badClock);badClock.dispatchDesktop(true,b);
    check(b.powers==0,"no delayed shutdown after invalid state");

    ServerRuntime android(RuntimeMode::Reminder,raw(0),wall(0));Actions c;
    check(android.command(true,0)&&android.checkpoint(wall(0),true),"reminder command");
    check(!android.dispatchDesktop(true,c)&&android.dispatchReminder(reminders)&&reminders.shown==1,"isolated reminder adapter");
    commit(android);android.advance(raw(59),wall(59));android.checkpoint(wall(59));commit(android);
    android.advance(raw(60),wall(60));android.checkpoint(wall(60));commit(android);
    android.dispatchReminder(reminders);android.dispatchReminder(reminders);
    check(reminders.shown==1&&c.locks==0&&c.powers==0,"no OS actions");
    android.command(false,30);android.checkpoint(wall(60),true);android.dispatchReminder(reminders);
    check(reminders.cleared==1&&android.timer().state==Timer::Running,"reminder cleared on START");
    std::cout<<"server_runtime: checkpoint coalescing, stale ack, expiry, clock failure, stop, reminder isolation PASS\n";
}
