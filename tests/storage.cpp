#include "../server_storage.hpp"
#include "../async_server_storage.hpp"
#include "mock_vault.hpp"
#include <QTemporaryDir>
#include <QCoreApplication>
#include <cstdlib>
#include <iostream>
void check(bool v,const char* msg){if(!v){std::cerr<<"FAIL: "<<msg<<"\n";std::abort();}}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    QTemporaryDir dir;check(dir.isValid(),"temp");
    QSettings settings(dir.filePath("server.ini"),QSettings::IniFormat);
    MockVault vault;
    const QByteArray key(64,'a'),other(64,'b');
    constexpr qint64 wall=1760000000000LL;
    settings.setValue("pairingKey",key);
    settings.setValue("timer/state",int(Timer::Running));
    settings.setValue("timer/left",120);
    settings.setValue("timer/limit",7200);
    settings.setValue("timer/mac",snapshotMac(key,Timer::Running,120,7200));
    settings.sync();
    qpc::ServerStorage storage(settings,vault);auto loaded=storage.load(wall);
    check(loaded.error.isEmpty()&&loaded.migrated&&loaded.key==key&&loaded.snapshot&&loaded.snapshot->leftMs==120000,"legacy migration");
    const auto snap=*loaded.snapshot;
    vault.failSeal=true;
    check(!storage.save(key,snap)&&settings.contains("pairingKey")&&!settings.contains("server/v4"),"failed migration preserves legacy");
    vault.failSeal=false;
    check(storage.save(key,snap),"commit");
    check(!settings.contains("pairingKey")&&!settings.contains("timer/state"),"legacy removed");
    check(!settings.value("server/v4").toByteArray().contains(key),"key not in settings");
    qpc::ServerStorage storage2(settings,vault);
    loaded=storage2.load(wall+10000);
    check(loaded.error.isEmpty()&&loaded.key==key&&loaded.snapshot&&loaded.snapshot->wallMs==wall,"reload");
    const int count=vault.counter;
    check(storage2.save(key,snap)&&vault.counter==count,"no new secret each second");
    const auto oldRecord=settings.value("server/v4");
    vault.failSeal=true;
    check(!storage2.save(other,snap)&&settings.value("server/v4")==oldRecord,"failed rotation preserves old");
    vault.failSeal=false;vault.failRetire=true;
    check(storage2.save(other,snap)&&!storage2.warningString().isEmpty(),"rotation cleanup failure warning");
    vault.failRetire=false;
    qpc::ServerStorage storage3(settings,vault);
    loaded=storage3.load(wall);
    check(loaded.error.isEmpty()&&loaded.key==other&&loaded.snapshot,"new key");
    auto o=QJsonDocument::fromJson(settings.value("server/v4").toByteArray()).object();
    o["snapshot"]="3 1 60000 7200 1760000000000";settings.setValue("server/v4",QJsonDocument(o).toJson());settings.sync();
    qpc::ServerStorage storage4(settings,vault);
    loaded=storage4.load(wall);
    check(loaded.error.isEmpty()&&loaded.damagedSnapshot&&!loaded.snapshot,"tamper rejected");
    vault.failOpen=true;
    const auto damaged=settings.value("server/v4");
    check(!storage4.load(wall).error.isEmpty()&&settings.value("server/v4")==damaged,"unavailable vault does not overwrite");
    vault.failOpen=false;
    o["key"]="invalid";settings.setValue("server/v4",QJsonDocument(o).toJson());settings.sync();
    qpc::ServerStorage storage5(settings,vault);
    check(!storage5.load(wall).error.isEmpty(),"bad key rejected");
    // v3 timestamp survives migration exactly.
    QSettings old(dir.filePath("v3.ini"),QSettings::IniFormat);
    auto payload=QByteArray::fromStdString(qpc::serializeSnapshot(snap));
    old.setValue("server/v3",QJsonDocument(QJsonObject{{"version",3},{"protection","profile"},
        {"key",QString::fromLatin1(key.toBase64())},{"snapshot",QString::fromLatin1(payload)},
        {"tag",QString::fromLatin1(mac(key,"timer-v3 "+payload))}}).toJson(QJsonDocument::Compact));
    old.sync();
    qpc::ServerStorage storage6(old,vault);auto v3=storage6.load(wall+30000);
    check(v3.migrated&&v3.snapshot&&v3.snapshot->wallMs==wall&&v3.key==key,"v3 migration keeps timestamp");
    check(storage6.save(key,*v3.snapshot)&&!old.contains("server/v3"),"v3 migrated");
    // Mode and exact active budget are part of the authenticated snapshot.
    qpc::Snapshot screen{Timer::Running,123456,7200,wall,qpc::ClockMode::ActiveScreen};
    check(storage6.save(key,screen),"save active screen snapshot");
    qpc::ServerStorage storage7(old,vault);
    auto loadedScreen=storage7.load(wall+qpc::dayMs);
    check(loadedScreen.snapshot&&loadedScreen.snapshot->clockMode==qpc::ClockMode::ActiveScreen
        &&loadedScreen.snapshot->leftMs==123456,"reload active budget and mode");
    auto modeTamper=QJsonDocument::fromJson(old.value("server/v4").toByteArray()).object();
    auto text=modeTamper.value("snapshot").toString();
    check(text.startsWith("4 A "),"screen payload");
    modeTamper["snapshot"]="3 "+text.mid(4);
    old.setValue("server/v4",QJsonDocument(modeTamper).toJson());old.sync();
    loadedScreen=storage7.load(wall);
    check(loadedScreen.damagedSnapshot&&!loadedScreen.snapshot,"mode change without MAC rejected");
    // The recovery opener must validate existing UUID, key and signed snapshot.
    auto path=dir.filePath("retry.ini");
    qpc::ServerWorkerState worker([&]{return std::make_unique<QSettings>(path,QSettings::IniFormat);},vault);
    auto init=worker.init();
    check(init.ok&&init.durable&&worker.reopen(),"fresh QSettings instance with same authenticated profile");
    const auto realPath=path;
    path=dir.filePath("missing.ini");
    check(!worker.reopen()&&!worker.save(init.key,init.snapshot).durable
        &&!worker.profile,"missing profile is not recreated");
    QSettings absent(path,QSettings::IniFormat);
    check(!absent.contains("server/v4"),"no new profile after failed recovery");
    path=realPath;
    check(worker.reopen()&&worker.save(init.key,init.snapshot).durable,"existing profile recovered");
    worker.profile.reset();
    QSettings changed(path,QSettings::IniFormat);
    changed.setValue("id","{a5b8ea99-0b95-4b5c-b78c-4c806a22ab11}");changed.sync();
    check(!worker.reopen(),"different UUID rejected");
    changed.setValue("id",init.id);changed.sync();
    qpc::ServerStorage different(changed,vault);
    check(different.load(wall).error.isEmpty()&&different.save(other,init.snapshot),"replace test key");
    check(!worker.reopen()&&!worker.save(init.key,init.snapshot).durable,"different key rejected");
    std::cout<<"Mock vault: migration, failures, rotation, immutable old record and corrupted snapshots: PASS\n";
}
