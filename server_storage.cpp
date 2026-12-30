#include "server_storage.hpp"
#include "vault_transaction.hpp"
#include <QJsonDocument>
#include <QJsonObject>
namespace qpc {
namespace {
constexpr auto recordName="server/v4";
constexpr auto legacyRecord="server/v3";
QByteArray signSnapshot(const QByteArray& key,const QByteArray& payload){return mac(key,"timer-v3 "+payload);}
}
ServerStorage::Loaded ServerStorage::load(qint64 wall){
    Loaded result;sealed_.clear();currentKey_.clear();legacy_=false;error_.clear();warning_.clear();
    settings_.sync();
    if(settings_.status()!=QSettings::NoError){result.error="Ошибка чтения настроек";return result;}
    const bool modern=settings_.contains(recordName);
    if(modern||settings_.contains(legacyRecord)){
        const auto raw=settings_.value(modern?recordName:legacyRecord).toByteArray();
        if(raw.size()>400000){result.error="Слишком большой контейнер настроек";return result;}
        const auto doc=QJsonDocument::fromJson(raw);
        const auto o=doc.object();
        if(!doc.isObject()||o.value("version").toInt()!=(modern?4:3)){
            result.error="Несовместимый или повреждённый контейнер ключа";return result;
        }
        const auto protectedValue=QByteArray::fromBase64(o.value("key").toString().toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
        const auto kind=o.value("protection").toString();
        if(modern){
            if(kind!=vault_.kind()){result.error="Контейнер принадлежит другому системному хранилищу";return result;}
            if(!vault_.open("server",protectedValue,result.key,result.error)){if(result.error.isEmpty())result.error="Хранилище ключа недоступно";return result;}
            sealed_=protectedValue;currentKey_=result.key;
        }else{
            // v3 был открытым на Linux/macOS и DPAPI без entropy на Windows.
            if(kind=="profile")result.key=protectedValue;
            else if(kind=="dpapi-user"){
                if(!vault_.openLegacyDpapi(protectedValue,result.key,result.error))return result;
            }else{result.error="Неизвестный формат старого ключа";return result;}
            legacy_=true;result.migrated=true;
        }
        if(!wire::hex64(view(result.key))){result.error="Невозможно прочитать ключ сопряжения";return result;}
        const auto payload=o.value("snapshot").toString().toLatin1();
        // HMAC охватывает весь payload, включая префикс режима 4 A.
        // Для старого снимка 3 домен и формат остаются прежними.
        if(equalMac(o.value("tag").toString().toLatin1(),signSnapshot(result.key,payload)))
            result.snapshot=parseSnapshot(view(payload));
        result.damagedSnapshot=!result.snapshot.has_value();
        return result;
    }
    const bool hasKey=settings_.contains("pairingKey");
    const bool hasTimer=settings_.contains("timer/state")||settings_.contains("timer/left")
        ||settings_.contains("timer/limit")||settings_.contains("timer/mac");
    if(hasKey)result.key=settings_.value("pairingKey").toByteArray();
    else if(!hasTimer)result.key=randomKey();
    if(!wire::hex64(view(result.key))){result.error="Старый ключ отсутствует или повреждён";return result;}
    legacy_=hasKey||hasTimer;result.migrated=legacy_;
    if(hasTimer){
        bool a=false,b=false,c=false;
        const auto st=settings_.value("timer/state").toInt(&a);
        const auto left=settings_.value("timer/left").toLongLong(&b);
        const auto lim=settings_.value("timer/limit").toLongLong(&c);
        if(a&&b&&c&&left>=0&&left<=86400&&equalMac(settings_.value("timer/mac").toByteArray(),snapshotMac(result.key,st,left,lim))){
            Snapshot snap{st,left*1000,lim,wall};
            if(validSnapshot(snap))result.snapshot=snap;
        }
        result.damagedSnapshot=!result.snapshot.has_value();
    }
    return result;
}
bool ServerStorage::save(const QByteArray& key,const Snapshot& snap){
    error_.clear();
    if(!wire::hex64(view(key))||!validSnapshot(snap)){error_="Недопустимый ключ или снимок";return false;}
    QByteArray next;
    const auto prior=settings_.value(recordName);
    const bool hadPrior=settings_.contains(recordName);
    const auto payload=QByteArray::fromStdString(serializeSnapshot(snap));
    const auto commit=replaceSecret<QByteArray>(sealed_,
        [&]()->std::optional<QByteArray>{
            if(key==currentKey_&&!sealed_.isEmpty())return sealed_;
            QByteArray handle;
            if(!vault_.seal("server",key,handle,error_)){if(error_.isEmpty())error_="Не удалось защитить ключ";return {};}
            QByteArray verified;
            if(!vault_.open("server",handle,verified,error_)||!equalMac(verified,key)){
                if(error_.isEmpty())error_="Проверка нового ключа не пройдена";
                return {};
            }
            return handle;
        },
        [&](const QByteArray& handle){
            const auto data=QJsonDocument(QJsonObject{{"version",4},{"protection",vault_.kind()},
                {"key",QString::fromLatin1(handle.toBase64())},{"snapshot",QString::fromLatin1(payload)},
                {"tag",QString::fromLatin1(signSnapshot(key,payload))}}).toJson(QJsonDocument::Compact);
            settings_.setValue(recordName,data);settings_.sync();
            if(settings_.status()!=QSettings::NoError){
                if(hadPrior)settings_.setValue(recordName,prior);else settings_.remove(recordName);
                settings_.sync();error_="Ошибка записи настроек; защищённые записи сохранены для восстановления";return false;
            }
            next=handle;return true;
        },
        [&](const QByteArray& old){
            QString e;
            if(!vault_.retire("server",old,e)){warning_="Новый ключ сохранён, старая запись хранилища не удалена: "+e;return false;}
            return true;
        });
    if(commit==VaultCommit::StageFailed||commit==VaultCommit::PublishFailed)return false;
    sealed_=next;currentKey_=key;
    if(legacy_||settings_.contains(legacyRecord)||settings_.contains("pairingKey")||settings_.contains("timer/state")){
        settings_.remove(legacyRecord);settings_.remove("pairingKey");settings_.remove("timer");settings_.sync();
        legacy_=settings_.status()!=QSettings::NoError;
        if(legacy_)warning_="Защищённая запись сохранена; не удалось удалить старые настройки";
    }
    return true;
}
}
