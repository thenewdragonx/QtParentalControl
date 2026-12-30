#include "../reminder_network.hpp"
#include "../network.hpp"
#include <QCoreApplication>
#include <QEventLoop>
#include <QTimer>
#include <cstdlib>
#include <iostream>
using namespace qpc;
using namespace std::chrono_literals;
constexpr std::int64_t epoch=1767225600000LL;
auto raw(int s){return Timer::Clock::time_point{}+std::chrono::seconds(s);}
auto wall(int s){return epoch+1000LL*s;}
void check(bool ok,const char* msg){if(!ok){std::cerr<<msg<<'\n';std::exit(1);}}
struct Reminders:ReminderPort{
    int shown=0,cleared=0;
    void showBreak()override{++shown;}
    void clearBreak()override{++cleared;}
};
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    const QString id="{baa42317-2341-4888-b3a0-cdd2c6dc34ff}";
    const QByteArray key(64,'a'),wrong(64,'b');
    ReminderService service;Reminders reminders;
    Snapshot idle{Timer::Idle,0,7200,wall(0)};
    auto first=service.begin(true);check(first.has_value(),"start");
    check(!reminderDeviceInfo(service,*first,id,"test",wall(0)),"no announcement before foreground");
    check(service.foregroundResult(*first,true)&&service.storageResult(service.ticket(),true,raw(0),wall(0),idle),"load");
    ServiceTicket online{};
    int accepted=0;
    CommandServer listener(id,key,[&](const Action& action){
        const auto result=service.command(online,action.lock,action.seconds,raw(0),wall(0),reminders);
        if(result)++accepted;
        return result;
    });
    check(listener.listen(QHostAddress::LocalHost,0)&&service.networkResult(service.ticket(),true),"loopback listener");
    online=service.ticket();
    auto info=reminderDeviceInfo(service,online,id,"test",wall(0));
    check(info&&info->kind=="android"&&info->capabilities.contains("reminder"),"honest reminder mode");
    auto packet=parseAnnouncement(makeAnnouncement(*info,key),wall(0)/1000);
    check(packet&&verifyAnnouncement(*packet,key)&&!verifyAnnouncement(*packet,wrong)
        &&packet->info.capabilities.contains("reminder"),"signed capability");
    CommandClient client;
    auto send=[&](const QByteArray& usedKey,bool lock,int seconds,bool expected){
        QEventLoop loop;QTimer timeout;timeout.setSingleShot(true);
        QObject::connect(&timeout,&QTimer::timeout,&loop,&QEventLoop::quit);
        bool done=false,result=false;
        check(client.send(QHostAddress::LocalHost,listener.port(),id,usedKey,lock,seconds,
            [&](bool ok,QString){done=true;result=ok;loop.quit();}),"start command");
        timeout.start(3000);if(!done)loop.exec();
        client.cancel();check(done&&result==expected,"authenticated command outcome");
    };
    send(wrong,true,0,false);check(accepted==0&&reminders.shown==0,"wrong key no effect");
    send(key,false,120,true);check(service.state(wall(0))->state==Timer::Running&&accepted==1,"START");
    send(key,true,0,true);check(reminders.shown==1&&accepted==2,"LOCK means reminder");
    check(service.networkLost(online)&&!reminderDeviceInfo(service,online,id,"test",wall(0)),"offline discovery disabled");
    // Deliberately leave listener open for one exchange to verify no false ACK
    // even if a transport callback arrives after lifecycle state changed.
    send(key,false,120,false);check(accepted==2&&reminders.cleared==0,"stale listener command not acknowledged");
    listener.close();
    check(service.tick(raw(60),wall(60),reminders)&&service.state(wall(60))->state==Timer::Expired,"offline timer");
    const auto stop=service.requestStop(raw(60),wall(60));
    check(stop&&stop->finalSnapshot&&service.stopped(stop->ticket),"stop");
    auto next=service.begin(true);check(next&&service.foregroundResult(*next,true),"screen start");
    check(service.storageResult(service.ticket(),true,raw(0),wall(0),
        Snapshot{Timer::Running,50000,60,wall(0),ClockMode::ActiveScreen}),"screen restore");
    check(service.networkResult(service.ticket(),true),"screen online");
    auto screenTicket=service.ticket();
    check(service.tick(raw(0),wall(0),reminders,ScreenSample{0,1,ScreenPresence::Inactive}),"screen pause");
    auto screen=reminderDeviceInfo(service,screenTicket,id,"test",wall(0));
    check(screen&&screen->remaining==50&&screen->capabilities.contains("screen-time")
        &&screen->capabilities.contains("screen-paused")&&screen->capabilities.contains("storage-pending"),"auth pause metadata");
    auto signedScreen=parseAnnouncement(makeAnnouncement(*screen,key),wall(0)/1000);
    check(signedScreen&&verifyAnnouncement(*signedScreen,key),"signed active screen payload");
    auto bad=*screen;bad.capabilities.removeAll("screen-paused");bad.capabilities.append("screen-counting");
    auto forged=parseAnnouncement(makeAnnouncement(bad,wrong),wall(0)/1000);
    check(forged&&!verifyAnnouncement(*forged,key),"untrusted screen state rejected by MAC");
    auto failed=service.takeWrite();check(failed&&service.completeWrite(failed->generation,failed->job.revision,false),"failed checkpoint");
    auto unhealthy=reminderDeviceInfo(service,screenTicket,id,"test",wall(0));
    check(unhealthy&&unhealthy->capabilities.contains("storage-error")&&!unhealthy->capabilities.contains("storage-ok"),"storage failure advertised");
    auto signedFailure=parseAnnouncement(makeAnnouncement(*unhealthy,key),wall(0)/1000);
    check(signedFailure&&verifyAnnouncement(*signedFailure,key)&&signedFailure->info.capabilities.contains("storage-error"),"signed storage fault");
    check(service.tick(raw(1),wall(1),reminders,ScreenSample{1000,1,ScreenPresence::Inactive}),"retry tick");
    auto recovered=service.takeWrite();check(recovered&&service.completeWrite(recovered->generation,recovered->job.revision,true),"retry committed");
    auto healthy=reminderDeviceInfo(service,screenTicket,id,"test",wall(1));
    check(healthy&&healthy->capabilities.contains("storage-ok")&&!healthy->capabilities.contains("storage-error"),"storage recovery advertised");
    auto screenStop=service.requestStop(raw(1),wall(1));
    check(screenStop&&service.stopped(screenStop->ticket),"screen stop");
    std::cout<<"service_integration: signed reminder announcement, authenticated loopback command, no ACK after lifecycle change PASS\n";
}
