#pragma once
#include "async_storage.hpp"
#include "server_storage.hpp"
#include "server_session.hpp"
#include <QDateTime>
#include <functional>
#include <memory>

namespace qpc {
struct ServerInit : StorageResult {
    QString id,protection;
    QByteArray key;
    Snapshot snapshot;
    RestoreResult restored=RestoreResult::Restored;
    bool allowShutdown=false;
};
struct ServerWorkerState {
    using SettingsFactory=std::function<std::unique_ptr<QSettings>()>;
    struct Profile {
        std::unique_ptr<QSettings> settings;
        ServerStorage storage;
        Profile(std::unique_ptr<QSettings> s,Vault& vault):settings(std::move(s)),storage(*settings,vault){
            settings->setAtomicSyncRequired(true);
        }
    };
    SettingsFactory factory;
    Vault& vault;
    std::unique_ptr<Profile> profile;
    QByteArray key;
    QString identity;
    bool initialized=false,activeScreenAllowed=false;
    explicit ServerWorkerState(SettingsFactory make=[]{
        return std::make_unique<QSettings>("QtParentalControl","Server");
    },Vault& v=platformVault()):factory(std::move(make)),vault(v),profile(std::make_unique<Profile>(factory(),vault)){}
    // QSettings::status retains its first error for that instance. A
    // recovery must not merely clear the runtime error or recreate a
    // missing profile: reopen and validate the existing authenticated record.
    bool reopen(){
        if(!initialized)return false;
        profile.reset();
        auto candidate=std::make_unique<Profile>(factory(),vault);
        auto& settings=*candidate->settings;
        settings.sync();
        if(settings.status()!=QSettings::NoError||settings.value("id").toString()!=identity
            ||!settings.contains("server/v4"))return false;
        auto loaded=candidate->storage.load(QDateTime::currentMSecsSinceEpoch());
        if(!loaded.error.isEmpty()||!loaded.snapshot||loaded.damagedSnapshot
            ||!equalMac(loaded.key,key)||settings.status()!=QSettings::NoError
            ||(!activeScreenAllowed&&loaded.snapshot->clockMode!=ClockMode::Session))return false;
        profile=std::move(candidate);return true;
    }
    bool ensureProfile(){
        return initialized&&((profile&&profile->settings->status()==QSettings::NoError)||reopen());
    }
    StorageResult save(const QByteArray& requested,const Snapshot& snap){
        StorageResult r;
        if(!ensureProfile()){r.error="Не удалось подтвердить существующий защищённый профиль";return r;}
        auto& settings=*profile->settings;
        auto& storage=profile->storage;
        r.ok=storage.save(requested,snap);r.error=storage.errorString();r.warning=storage.warningString();
        if(r.ok)key=requested;
        r.durable=r.ok&&settings.status()==QSettings::NoError;
        if(r.ok&&!r.durable&&r.warning.isEmpty())r.warning="Ошибка синхронизации настроек";
        return r;
    }
    StorageResult setShutdown(bool enabled){
        StorageResult r;
        if(!ensureProfile()){r.error="Защищённый профиль недоступен";return r;}
        auto& settings=*profile->settings;
        settings.setValue("allowShutdown",enabled);settings.sync();
        r.ok=settings.status()==QSettings::NoError;r.durable=r.ok;
        if(!r.ok)r.error="Ошибка сохранения разрешения на выключение";
        return r;
    }
    ServerInit init(bool allowActiveScreen=false){
        ServerInit r;
        if(initialized||!profile){r.error="Повторная инициализация не разрешена";return r;}
        auto& settings=*profile->settings;auto& storage=profile->storage;
        activeScreenAllowed=allowActiveScreen;settings.sync();
        r.id=settings.value("id",QUuid::createUuid().toString()).toString();
        if(!validId(r.id))r.id=QUuid::createUuid().toString();
        auto loaded=storage.load(QDateTime::currentMSecsSinceEpoch());
        if(!loaded.error.isEmpty()){r.error=loaded.error;return r;}
        if(!allowActiveScreen&&loaded.snapshot&&loaded.snapshot->clockMode==ClockMode::ActiveScreen){
            r.error="Профиль активного экрана предназначен для Android";return r;
        }
        const auto wall=QDateTime::currentMSecsSinceEpoch();
        ServerSession session(Timer::Clock::now(),wall,loaded.snapshot,loaded.damagedSnapshot);
        r.restored=session.restored();r.snapshot=session.snapshot(wall);r.key=loaded.key;
        r.protection=storage.protectionName();
        r.allowShutdown=settings.value("allowShutdown",false).toBool();
        settings.setValue("id",r.id);identity=r.id;
        initialized=true;
        // Initial save must use the settings object already loaded above;
        // no restart/reopen until it is confirmed.
        r.ok=storage.save(r.key,r.snapshot);r.durable=r.ok&&settings.status()==QSettings::NoError;
        r.error=storage.errorString();r.warning=storage.warningString();
        if(r.ok)key=r.key;
        if(!r.durable){initialized=false;r.allowShutdown=false;}
        return r;
    }
};
class AsyncServerStore {
    SerialWorker<ServerWorkerState> worker_;
public:
    template<class Done> bool init(Done done,bool allowActiveScreen=false){return worker_.submit([allowActiveScreen](auto& s){return s.init(allowActiveScreen);},std::move(done));}
    template<class Done> bool save(Snapshot snap,Done done){
        return worker_.submit([snap](auto& s){return s.save(s.key,snap);},std::move(done));
    }
    template<class Done> bool rotate(QByteArray key,Snapshot snap,Done done){
        return worker_.submit([key=std::move(key),snap](auto& s){return s.save(key,snap);},std::move(done));
    }
    template<class Done> bool setShutdown(bool enabled,Done done){
        return worker_.submit([enabled](auto& s){return s.setShutdown(enabled);},std::move(done));
    }
    StorageResult finish(Snapshot snap){
        // The final operation is awaited by close(); no GUI callback is needed.
        StorageResult result;
        const bool accepted=worker_.submit([&result,snap](auto& s){
            result=s.save(s.key,snap);return true;
        },[](bool){});
        worker_.close();
        if(!accepted)result.error="Финальный снимок не принят очередью";
        return result;
    }
    void close(){worker_.close();}
};
}
