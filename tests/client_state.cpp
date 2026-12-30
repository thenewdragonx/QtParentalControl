#include "../client_state.hpp"
#include <cstdlib>
#include <iostream>
using namespace qpc;
void check(bool v,const char* msg){if(!v){std::cerr<<"FAIL "<<msg<<"\n";std::exit(1);}}
int main(){
    int valid=0;
    for(int h=-1;h<=25;++h)for(int m=-1;m<=60;++m){
        const auto d=clientDuration(h,m);
        const bool shape=h>=0&&h<=24&&m>=0&&m<=59&&(h!=24||m==0);
        check(d.has_value()==shape,"fields validation");
        if(d&&validClientLimit(*d))++valid;
    }
    check(valid==1440,"all 1440 minute limits");
    check(normalizeClientLimit(-1)==7200&&normalizeClientLimit(1)==7200&&normalizeClientLimit(86401)==7200,"malformed stored preferences default");
    ClientDeviceState pc,phone;
    pc.syncSaved(7200,DeviceKind::Desktop);
    phone.syncSaved(3600,DeviceKind::Android);
    check(pc.saved()==7200&&phone.saved()==3600,"individual saved limits");
    check(pc.edit(0,45)&&pc.draft()==2700&&pc.dirty()&&phone.draft()==3600,"draft does not affect other device");
    pc.syncSaved(7200,DeviceKind::Desktop);
    check(pc.draft()==2700&&pc.dirty(),"preserve unsaved draft on reload");
    pc.syncSaved(2700,DeviceKind::Desktop);
    check(!pc.dirty(),"saved draft acknowledged");
    check(pc.edit(24,0)&&pc.draftValid()&&!pc.edit(24,1)&&pc.draft()==86400,"24 hour boundary");
    pc.discard();check(pc.draft()==2700,"discard to saved");
    check(pc.edit(0,0)&&!pc.draftValid(),"zero draft not command");
    ClientObservation a{DeviceKind::Desktop,Timer::Running,7200,100,true,true};
    ClientObservation b{DeviceKind::Android,Timer::Locked,60,100,true,false};
    check(pc.observe(a,1000)&&phone.observe(b,1000),"accept current observations");
    check(pc.commandAllowed(true,1000)&&!pc.commandAllowed(false,1000),"lock allowed despite invalid time");
    pc.discard();
    check(pc.commandAllowed(false,1000)&&!phone.commandAllowed(false,1000),"capabilities gate per device");
    check(pc.remaining(3999)==7198&&phone.remaining(3999)==58,"local monotonic estimate");
    check(!pc.observe(a,5000),"equal timestamp duplicate ignored");
    auto old=a;old.issued=99;old.remaining=123;
    check(!pc.observe(old,6000)&&pc.remaining(6000)==7195,"old packet no rollback");
    check(pc.online(13000)&&!pc.online(13001),"online expiry boundary");
    check(!pc.remaining(13001)&&!pc.commandAllowed(true,13001)&&pc.kind()==DeviceKind::Desktop,"offline hides time and rejects action");
    check(!pc.observe(old,32999)&&pc.observe(old,33000),"clock recovery after replay hold");
    check(pc.remaining(33000)==123,"reacquired timestamp");
    a.issued=102;a.remaining=1;
    check(pc.observe(a,34000)&&pc.remaining(35100)==0&&pc.current(35100)->state==Timer::Running,"no fabricated state transition");
    a.state=Timer::Expired;a.remaining=0;a.issued=103;
    check(pc.observe(a,36000)&&!pc.remaining(36000)&&pc.current(36000)->state==Timer::Expired,"confirmed expiry");
    a.state=Timer::Locked;a.remaining=61;a.issued=104;
    check(!pc.observe(a,37000),"invalid grace duration");
    a.state=Timer::Idle;a.remaining=1;
    check(!pc.observe(a,37000),"invalid idle duration");
    a.remaining=0;a.kind=DeviceKind::Unknown;check(!pc.observe(a,37000),"unknown advertised kind");
    a.kind=DeviceKind::Desktop;a.issued=0;check(!pc.observe(a,37000),"invalid issued");
    a.issued=104;check(!pc.observe(a,35000),"nonmonotonic receive timestamp rejected");
    phone.invalidate();
    check(!phone.online(1000)&&!phone.current(1000)&&phone.kind()==DeviceKind::Android&&phone.saved()==3600,"suspend keeps identity and limit");
    b.issued=101;check(phone.observe(b,40000)&&phone.current(40000)->state==Timer::Locked,"resume requires fresh observation");
    check(!pc.online(50000)&&phone.online(50000),"independent last seen");
    ClientDeviceState reminderDevice;
    ClientObservation notice{DeviceKind::Android,Timer::Locked,60,200,true,true,true};
    check(reminderDevice.observe(notice,1000)&&reminderDevice.current(1000)->reminderOnly,"signed reminder mode represented");
    notice.kind=DeviceKind::Desktop;notice.issued=201;
    check(!reminderDevice.observe(notice,2000),"reminder-only flag invalid on desktop");
    ClientObservation managed{DeviceKind::Android,Timer::Locked,60,300,true,true,true,AppPolicyStatus::Suspended};
    check(validObservation(managed),"managed suspension signed observation");
    managed.state=Timer::Running;check(!validObservation(managed),"no suspended flag with running timer");
    managed.appPolicy=AppPolicyStatus::Fault;check(!validObservation(managed),"fault cannot advertise lock");
    managed.canLock=false;check(validObservation(managed),"fault may advertise release");
    managed.reminderOnly=false;check(!validObservation(managed),"legacy reminder marker required");
    managed.reminderOnly=true;managed.kind=DeviceKind::Desktop;check(!validObservation(managed),"managed policy only Android");
    managed.kind=DeviceKind::Android;managed.appPolicy=AppPolicyStatus::Invalid;check(!validObservation(managed),"contradictory markers");
    ClientDeviceState screenDevice;
    ClientObservation screen{DeviceKind::Android,Timer::Running,120,400,true,true,true,
                             AppPolicyStatus::None,ClientClockStatus::Counting};
    check(screenDevice.observe(screen,1000)&&screenDevice.remaining(5000)==120,"no client extrapolation in screen mode");
    screen.issued=401;screen.clock=ClientClockStatus::Paused;screen.remaining=118;
    check(screenDevice.observe(screen,6000)&&screenDevice.remaining(10000)==118,"authenticated pause");
    screen.issued=402;screen.clock=ClientClockStatus::Unknown;
    check(screenDevice.observe(screen,11000)&&screenDevice.remaining(17000)==118,"unknown retains last signed remainder");
    screen.state=Timer::Locked;screen.clock=ClientClockStatus::ScreenIdle;screen.remaining=60;screen.issued=403;
    check(screenDevice.observe(screen,18000)&&screenDevice.remaining(23000)==55,"grace still elapsed");
    screen.state=Timer::Running;check(!validObservation(screen),"running screen mode requires status marker");
    screen.clock=ClientClockStatus::Paused;screen.kind=DeviceKind::Desktop;check(!validObservation(screen),"screen status Android only");
    screen.kind=DeviceKind::Android;screen.reminderOnly=false;check(!validObservation(screen),"screen mode requires reminder marker");
    screen.reminderOnly=true;screen.clock=ClientClockStatus::Invalid;check(!validObservation(screen),"invalid clock markers rejected");
    using H=StorageHealth;
    const H expected[]{H::Unknown,H::Committed,H::Pending,H::Invalid,H::Failed,H::Invalid,H::Invalid,H::Invalid};
    for(int m=0;m<8;++m)check(storageHealth(m&1,m&2,m&4)==expected[m],"all storage marker combinations");
    screen.clock=ClientClockStatus::Counting;screen.state=Timer::Running;
    screen.storage=StorageHealth::Failed;screen.issued=404;
    check(screenDevice.observe(screen,24000)&&screenDevice.current(24000)->storage==StorageHealth::Failed,"authenticated storage failure");
    screen.storage=StorageHealth::Pending;screen.issued=405;
    check(screenDevice.observe(screen,26000)&&screenDevice.current(26000)->storage==StorageHealth::Pending,"pending storage");
    screen.storage=StorageHealth::Committed;screen.issued=406;
    check(screenDevice.observe(screen,28000)&&screenDevice.current(28000)->storage==StorageHealth::Committed,"confirmed recovery");
    screen.storage=StorageHealth::Invalid;check(!validObservation(screen),"conflicting storage markers");
    std::cout<<"client_state: 1440 limits, two devices, offline, timestamps, countdown, draft and resume PASS\n";
}
