#include "../network.hpp"
#include "../roster.hpp"
#include "mock_vault.hpp"
#include <QTemporaryDir>
#include <QEventLoop>
#include <iostream>
#include <cstdlib>

void require(bool value,const char* text){
    if(!value){std::cerr<<"FAIL: "<<text<<'\n';std::abort();}
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    const QString idA="{6724beb4-a346-4497-b253-79b7f57126a8}";
    const QString idB="{7724beb4-a346-4497-b253-79b7f57126a8}";
    const QByteArray keyA(64,'a'), keyB(64,'b'), keyC(64,'c'), cNonce(64,'d'),sNonce(64,'e');
    constexpr qint64 now=1760000000;
    qpc::DeviceInfo a;
    a.id=idA;a.name="PC";a.issued=now;a.state=1;a.remaining=7200;
    qpc::DeviceInfo b=a;b.id=idB;b.name="Phone";b.kind="android";
    auto announcedA=qpc::parseAnnouncement(qpc::makeAnnouncement(a,keyA),now);
    auto announcedB=qpc::parseAnnouncement(qpc::makeAnnouncement(b,keyB),now);
    require(announcedA.has_value()&&announcedB.has_value(),"parse A/B");
    require(qpc::verifyAnnouncement(*announcedA,keyA)&&!qpc::verifyAnnouncement(*announcedA,keyB),"key separation");
    require(announcedB->info.kind=="android"&&announcedB->info.capabilities.contains("start"),"metadata");
    require(!qpc::parseAnnouncement(qpc::makeAnnouncement(a,keyA),now+11),"expired");
    require(!qpc::parseAnnouncement(qpc::makeAnnouncement(a,keyA),now-11),"future");
    require(!qpc::parseAnnouncement(QByteArray(4097,'x'),now),"size limit");
    auto legacy=QJsonDocument::fromJson(announcedA->payload).object();
    legacy.remove("kind");legacy.remove("capabilities");
    auto sign=[&](const QJsonObject& o,const QByteArray& key) {
        auto p=QJsonDocument(o).toJson(QJsonDocument::Compact);
        return QJsonDocument(QJsonObject{{"payload",QString::fromLatin1(p.toBase64())},
            {"mac",QString::fromLatin1(mac(key,"qpc5-discovery "+p))}}).toJson(QJsonDocument::Compact);
    };
    auto legacyMessage=qpc::parseAnnouncement(sign(legacy,keyA),now);
    require(legacyMessage&&legacyMessage->info.kind=="desktop"&&legacyMessage->info.capabilities.contains("lock")
        &&qpc::verifyAnnouncement(*legacyMessage,keyA),"legacy QPC5");
    auto changed=legacy;changed["name"]="tampered";
    auto envelope=QJsonDocument::fromJson(sign(legacy,keyA)).object();
    envelope["payload"]=QString::fromLatin1(QJsonDocument(changed).toJson(QJsonDocument::Compact).toBase64());
    auto altered=qpc::parseAnnouncement(QJsonDocument(envelope).toJson(QJsonDocument::Compact),now);
    require(altered&&!qpc::verifyAnnouncement(*altered,keyA),"tamper discovery");

    QTemporaryDir tmp;
    require(tmp.isValid(),"temp dir");
    QSettings settings(tmp.filePath("test.ini"),QSettings::IniFormat);
    MockVault vault;
    qpc::Roster roster(vault);
    require(roster.load(settings)&&roster.entries().isEmpty(),"empty roster");
    require(!roster.pair(settings,*announcedA,keyB),"wrong key not saved");
    require(roster.pair(settings,*announcedA,keyA)&&roster.pair(settings,*announcedB,keyB),"pair two devices");
    require(roster.entries().value(idB).kind=="android"&&roster.entries().value(idA).limitSeconds==7200,"paired kind and default limit");
    require(roster.setLimit(settings,idA,1800)&&roster.setLimit(settings,idB,5400),"individual limits");
    const auto beforeInvalidLimit=settings.value("pairings/v2");
    require(!roster.setLimit(settings,idA,0)&&!roster.setLimit(settings,idA,86401)&&!roster.setLimit(settings,idA,61)
        &&settings.value("pairings/v2")==beforeInvalidLimit,"invalid local limits do not write");
    auto reused=qpc::parseAnnouncement(qpc::makeAnnouncement(b,keyA),now);
    require(reused&&!roster.pair(settings,*reused,keyA),"no duplicate key across UUIDs");
    qpc::Roster reload(vault);
    require(reload.load(settings)&&reload.entries().size()==2&&reload.entries().value(idB).key==keyB,"save and reload");
    require(reload.entries().value(idA).limitSeconds==1800&&reload.entries().value(idB).limitSeconds==5400
        &&reload.entries().value(idB).kind=="android","independent limits and kind survive restart");
    auto rotated=qpc::parseAnnouncement(qpc::makeAnnouncement(a,keyC),now);
    require(rotated&&reload.pair(settings,*rotated,keyC)&&reload.entries().value(idA).key==keyC,"explicit rotation");
    require(reload.entries().value(idA).limitSeconds==1800,"rotation preserves local limit");
    require(reload.remove(settings,idB)&&reload.load(settings)&&reload.entries().size()==1,"remove and reload");
    const auto stable=settings.value("pairings/v2");
    vault.failSeal=true;
    require(!reload.setLimit(settings,idA,7200)&&reload.entries().value(idA).limitSeconds==1800
        &&settings.value("pairings/v2")==stable,"failed limit commit preserves old value");
    vault.failSeal=false;require(reload.load(settings),"retry after limit write failure");vault.failSeal=true;
    require(!reload.remove(settings,idA)&&reload.entries().size()==1&&settings.value("pairings/v2")==stable,"failed commit retains roster");
    vault.failSeal=false;vault.failOpen=true;
    qpc::Roster unavailable(vault);
    require(!unavailable.load(settings)&&!unavailable.writable()&&unavailable.entries().isEmpty(),"unavailable vault");
    require(settings.value("pairings/v2")==stable,"unavailable vault preserves settings");
    vault.failOpen=false;
    require(unavailable.load(settings)&&unavailable.entries().size()==1,"retry restores");
    settings.setValue("pairings/v1",QByteArray("[broken]"));
    settings.setValue("pairings/v2",QByteArray("[broken]"));settings.sync();
    qpc::Roster corrupt(vault);
    require(!corrupt.load(settings)&&!corrupt.writable()&&corrupt.entries().isEmpty(),"damaged secure settings fail closed");
    QSettings migration(tmp.filePath("migration.ini"),QSettings::IniFormat);
    migration.setValue("pairings/v1",QJsonDocument(QJsonArray{QJsonObject{
        {"id",idA},{"name","PC"},{"key",QString::fromLatin1(keyA)}}}).toJson(QJsonDocument::Compact));
    migration.sync();qpc::Roster migrating(vault);
    vault.failSeal=true;
    require(!migrating.load(migration)&&migration.contains("pairings/v1")&&!migration.contains("pairings/v2"),"failed legacy migration");
    vault.failSeal=false;
    require(migrating.load(migration)&&migrating.entries().size()==1&&!migration.contains("pairings/v1"),"legacy migration");

    require(migrating.entries().value(idA).limitSeconds==7200&&migrating.entries().value(idA).kind=="unknown","legacy defaults");
    QSettings oldV2(tmp.filePath("old-v2.ini"),QSettings::IniFormat);
    QByteArray oldHandle;QString oldError;
    auto oldPayload=QJsonDocument(QJsonArray{QJsonObject{
        {"id",idA},{"name","PC"},{"key",QString::fromLatin1(keyA)}}}).toJson(QJsonDocument::Compact);
    require(vault.seal("client",oldPayload,oldHandle,oldError),"old v2 mock");
    oldV2.setValue("pairings/v2",QJsonDocument(QJsonObject{{"version",2},{"protection",vault.kind()},
        {"handle",QString::fromLatin1(oldHandle.toBase64())}}).toJson(QJsonDocument::Compact));oldV2.sync();
    qpc::Roster oldRoster(vault);
    require(oldRoster.load(oldV2)&&oldRoster.entries().value(idA).limitSeconds==7200
        &&oldRoster.entries().value(idA).kind=="unknown","old protected roster defaults");
    require(oldRoster.setLimit(oldV2,idA,86400)&&oldRoster.load(oldV2)
        &&oldRoster.entries().value(idA).limitSeconds==86400,"old protected roster upgraded without container migration");

    qpc::ServerExchange serverExchange(idA.toLatin1(),keyA);
    qpc::ClientExchange clientExchange(idA.toLatin1(),keyA,cNonce,"QPC5 START 7200");
    auto hs=serverExchange.receive(clientExchange.first(),sNonce);
    require(hs.accepted&&!hs.action,"hello");
    auto command=clientExchange.receive(hs.reply);
    require(command.accepted&&!command.completed,"challenge");
    auto result=serverExchange.receive(command.reply,{});
    require(result.accepted&&result.action&&result.action->seconds==7200,"command action");
    require(clientExchange.receive(result.reply).completed,"reply");
    require(!serverExchange.receive(command.reply,{}).accepted,"same connection replay rejected");
    qpc::ServerExchange fresh(idA.toLatin1(),keyA);
    require(fresh.receive(clientExchange.first(),QByteArray(64,'f')).accepted,"fresh challenge");
    require(!fresh.receive(command.reply,{}).accepted,"different connection replay rejected");

    int countA=0,countB=0;
    qpc::Action lastA,lastB;
    qpc::CommandServer serverA(idA,keyA,[&](const qpc::Action& action){++countA;lastA=action;return true;});
    qpc::CommandServer serverB(idB,keyB,[&](const qpc::Action& action){++countB;lastB=action;return true;});
    require(serverA.listen(QHostAddress::LocalHost,0)&&serverB.listen(QHostAddress::LocalHost,0),"listen loopback");
    qpc::CommandClient client;
    auto run=[&](quint16 port,const QString& id,const QByteArray& key,bool lock,int seconds,bool expected,bool managed=false) {
        QEventLoop loop;
        QTimer timeout;timeout.setSingleShot(true);
        QObject::connect(&timeout,&QTimer::timeout,&loop,&QEventLoop::quit);
        bool called=false,ok=false;
        require(client.send(QHostAddress::LocalHost,port,id,key,lock,seconds,[&](bool success,QString){
            called=true;ok=success;loop.quit();
        },managed),"start loopback");
        timeout.start(3000);
        if(!called)loop.exec();
        client.cancel();
        require(called&&ok==expected,"loopback expected result");
    };
    run(serverA.port(),idA,keyA,false,7200,true);
    require(countA==1&&lastA.seconds==7200&&countB==0,"route A only");
    run(serverB.port(),idB,keyB,true,0,true);
    require(countA==1&&countB==1&&lastB.lock,"route B only");
    run(serverA.port(),idA,keyB,true,0,false);
    run(serverA.port(),idB,keyA,true,0,false);
    require(countA==1&&countB==1,"wrong key and UUID no actions");
    require(serverA.replaceKey(keyC),"server rotate");
    run(serverA.port(),idA,keyA,true,0,false);
    run(serverA.port(),idA,keyC,true,0,true);
    require(countA==2&&lastA.lock,"new key accepted and old key revoked");
    int gameCount=0;
    qpc::CommandServer games(idB,keyB,[&](const qpc::Action& action){
        require(action.managed,"managed scope passed to callback");++gameCount;return true;
    },true);
    require(games.listen(QHostAddress::LocalHost,0),"managed listener");
    run(games.port(),idB,keyB,true,0,false); // old client cannot restrict games
    run(serverB.port(),idB,keyB,true,0,false,true); // no managed action on ordinary endpoint
    require(gameCount==0&&countB==1,"scope mismatch no effects");
    run(games.port(),idB,keyB,true,0,true,true);
    run(games.port(),idB,keyB,false,7200,true,true);
    require(gameCount==2,"managed scope only");
    // Model abrupt close before ACK, plus authenticated ACK sent with FIN.
    // Keep each test in a separate server so no command is ever retried.
    for(int mode=0;mode<3;++mode){
        int applied=0;
        QTcpServer raw;
        require(raw.listen(QHostAddress::LocalHost,0),"raw loopback listener");
        QObject::connect(&raw,&QTcpServer::newConnection,&raw,[&]{
            auto* socket=raw.nextPendingConnection();
            auto peer=std::make_shared<qpc::ServerExchange>(idA.toLatin1(),keyA);
            auto consume=[&,socket,peer]{
                if(!socket->canReadLine())return;
                auto reply=peer->receive(socket->readLine(),sNonce);
                require(reply.accepted,"raw authenticated exchange");
                if(!reply.action){socket->write(reply.reply);return;}
                ++applied;
                if(mode==1){socket->write(reply.reply);socket->disconnectFromHost();}
                else if(mode==2){socket->write(reply.reply.left(reply.reply.size()-1));socket->disconnectFromHost();}
                else socket->disconnectFromHost();
            };
            QObject::connect(socket,&QTcpSocket::readyRead,socket,consume);
            if(socket->bytesAvailable())consume();
        });
        run(raw.serverPort(),idA,keyA,true,0,mode==1);
        require(applied==1,"one action without automatic retry");
    }
    std::cout<<"Discovery, settings, exchange, loopback, rotation, scope and close/ACK cases: PASS\n";
}
