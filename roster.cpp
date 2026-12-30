#include "roster.hpp"
#include "vault_transaction.hpp"
#include <QSet>
namespace qpc {
namespace {
constexpr auto setting="pairings/v2";
constexpr auto legacy="pairings/v1";
QByteArray serialize(const QMap<QString,PairingRecord>& entries){
    QJsonArray a;
    for(const auto& e:entries)a.append(QJsonObject{{"id",e.id},{"name",e.name},{"key",QString::fromLatin1(e.key)},{"limit",e.limitSeconds},{"kind",e.kind}});
    return QJsonDocument(a).toJson(QJsonDocument::Compact);
}
bool deserialize(const QByteArray& raw,QMap<QString,PairingRecord>& loaded){
    if(raw.size()>vaultMaxPlain)return false;
    QJsonParseError error;const auto doc=QJsonDocument::fromJson(raw,&error);
    if(error.error!=QJsonParseError::NoError||!doc.isArray()||doc.array().size()>maxDevices)return false;
    QSet<QByteArray> keys;const auto array=doc.array();
    for(const auto& v:array){
        if(!v.isObject())return false;
        const auto o=v.toObject();
        PairingRecord e{o.value("id").toString(),o.value("name").toString(),o.value("key").toString().toLatin1()};
        if(!validId(e.id)||!wire::hex64(view(e.key))||e.name.size()>100||loaded.contains(e.id)||keys.contains(e.key))return false;
        // Старые v1/v2 записи не содержат необязательные поля.
        // Ошибка в локальном предпочтении не делает действительный ключ нечитаемым.
        e.limitSeconds=normalizeClientLimit(o.value("limit").toInt(-1));
        const auto kind=o.value("kind").toString();
        if(kind=="desktop"||kind=="android")e.kind=kind;
        keys.insert(e.key);loaded.insert(e.id,e);
    }
    return true;
}
}
bool Roster::load(QSettings& settings){
    // Keep an already verified in-memory list on a transient reload failure.
    // On first launch entries_ is empty. Mutations are disabled until a verified load.
    writable_=false;error_.clear();warning_.clear();
    settings.sync();
    if(settings.status()!=QSettings::NoError){error_="Ошибка чтения настроек";return false;}
    QMap<QString,PairingRecord> loaded;QByteArray handle;
    if(settings.contains(setting)){
        const auto raw=settings.value(setting).toByteArray();
        if(raw.size()>400000){error_="Слишком большой защищённый список";return false;}
        const auto doc=QJsonDocument::fromJson(raw);const auto o=doc.object();
        if(!doc.isObject()||o.value("version").toInt()!=2||o.value("protection").toString()!=vault_.kind()){
            error_="Неподдерживаемый защищённый список";return false;
        }
        handle=QByteArray::fromBase64(o.value("handle").toString().toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
        QByteArray plain;
        if(!vault_.open("client",handle,plain,error_)){if(error_.isEmpty())error_="Хранилище списка недоступно";return false;}
        if(!deserialize(plain,loaded)){error_="Повреждён список сопряжений";return false;}
        entries_=loaded;handle_=handle;writable_=true;
        if(settings.contains(legacy)){
            settings.remove(legacy);settings.sync();
            if(settings.status()!=QSettings::NoError){warning_="Старый открытый список не удалён";writable_=false;}
        }
        return true;
    }
    if(settings.contains(legacy)){
        if(!deserialize(settings.value(legacy).toByteArray(),loaded)){error_="Повреждён старый список сопряжений";return false;}
        // Never use the old clear-text record as a fallback after failed migration.
        writable_=true;
        if(!commit(settings,loaded)){writable_=false;return false;}
        return true;
    }
    if(!handle_.isEmpty()||!entries_.isEmpty()){error_="Сохранённый список исчез; изменения запрещены";return false;}
    writable_=true;return true;
}
bool Roster::keyUsedByOther(const QByteArray& key,const QString& id)const{
    for(const auto& e:entries_)if(e.id!=id&&equalMac(e.key,key))return true;
    return false;
}
bool Roster::commit(QSettings& settings,const QMap<QString,PairingRecord>& replacement){
    if(!writable_){error_="Список доступен только для чтения";return false;}
    error_.clear();
    const QByteArray plain=serialize(replacement);QByteArray next;
    const bool hadPrior=settings.contains(setting);const auto prior=settings.value(setting);
    const auto result=replaceSecret<QByteArray>(handle_,
        [&]()->std::optional<QByteArray>{
            QByteArray handle;
            if(!vault_.seal("client",plain,handle,error_)){if(error_.isEmpty())error_="Не удалось защитить список";return {};}
            QByteArray check;
            if(!vault_.open("client",handle,check,error_)||check!=plain){
                if(error_.isEmpty())error_="Новый список не прошёл проверку";
                return {};
            }
            return handle;
        },
        [&](const QByteArray& handle){
            const auto record=QJsonDocument(QJsonObject{{"version",2},{"protection",vault_.kind()},
                {"handle",QString::fromLatin1(handle.toBase64())}}).toJson(QJsonDocument::Compact);
            settings.setValue(setting,record);settings.sync();
            if(settings.status()!=QSettings::NoError){
                if(hadPrior)settings.setValue(setting,prior);else settings.remove(setting);
                settings.sync();error_="Ошибка записи списка; защищённые записи сохранены для восстановления";return false;
            }
            next=handle;return true;
        },
        [&](const QByteArray& old){
            QString e;
            if(!vault_.retire("client",old,e)){warning_="Список сохранён, старая запись хранилища не удалена: "+e;return false;}
            return true;
        });
    if(result==VaultCommit::StageFailed||result==VaultCommit::PublishFailed){writable_=false;return false;}
    entries_=replacement;handle_=next;
    if(settings.contains(legacy)){
        settings.remove(legacy);settings.sync();
        if(settings.status()!=QSettings::NoError){warning_="Список сохранён, старый открытый список не удалён";writable_=false;}
    }
    return true;
}
bool Roster::pair(QSettings& settings,const Announcement& msg,const QByteArray& explicitKey){
    error_.clear();const auto& id=msg.info.id;
    if(!validId(id)||!verifyAnnouncement(msg,explicitKey)||keyUsedByOther(explicitKey,id)
        ||(!entries_.contains(id)&&entries_.size()>=maxDevices)){
        error_="Некорректное сопряжение, повтор ключа или переполнение списка";return false;
    }
    auto replacement=entries_;
    auto record=entries_.value(id); // При отзыве ключа сохраняем индивидуальное время.
    record.id=id;record.name=msg.info.name.left(100);record.key=explicitKey;
    record.kind=msg.info.kind=="android"?"android":"desktop";
    replacement.insert(id,record);
    return commit(settings,replacement);
}
bool Roster::setLimit(QSettings& settings,const QString& id,int seconds){
    error_.clear();
    if(!writable_){error_="Список доступен только для чтения";return false;}
    if(!entries_.contains(id)||!validClientLimit(seconds)){error_="Недопустимое устройство или лимит";return false;}
    if(entries_.value(id).limitSeconds==seconds)return true;
    auto replacement=entries_;replacement[id].limitSeconds=seconds;
    return commit(settings,replacement);
}
bool Roster::remove(QSettings& settings,const QString& id){
    if(!entries_.contains(id)){error_="Устройство не найдено";return false;}
    auto replacement=entries_;replacement.remove(id);return commit(settings,replacement);
}
}
