#include "vault.hpp"
#include <QUuid>
#include <QVariant>
#include <QStringList>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincrypt.h>
#elif defined(Q_OS_MACOS)
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#elif defined(Q_OS_ANDROID)
#include <QJniObject>
#elif defined(Q_OS_LINUX)
#include <QtDBus/QtDBus>
#endif

#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
namespace qpc {
struct BusSecret {
    QDBusObjectPath session;
    QByteArray parameters,value;
    QString contentType;
};
QDBusArgument& operator<<(QDBusArgument& a,const BusSecret& s){
    a.beginStructure();a<<s.session<<s.parameters<<s.value<<s.contentType;a.endStructure();return a;
}
const QDBusArgument& operator>>(const QDBusArgument& a,BusSecret& s){
    a.beginStructure();a>>s.session>>s.parameters>>s.value>>s.contentType;a.endStructure();return a;
}
}
Q_DECLARE_METATYPE(qpc::BusSecret)
#endif

namespace qpc {
namespace {
bool validScope(const QString& scope){return scope=="server"||scope=="client";}
[[maybe_unused]] QString refId(){return QUuid::createUuid().toString(QUuid::WithoutBraces);}
[[maybe_unused]] bool validRef(const QByteArray& id){
    const auto s=QString::fromLatin1(id);const QUuid u(s);
    return id.size()==36&&!u.isNull()&&u.toString(QUuid::WithoutBraces)==s;
}
#if defined(Q_OS_WIN)
bool dpapi(const QByteArray& input,const QByteArray& purpose,bool encrypt,QByteArray& output,QString& error){
    DATA_BLOB in{static_cast<DWORD>(input.size()),reinterpret_cast<BYTE*>(const_cast<char*>(input.constData()))};
    DATA_BLOB entropy{static_cast<DWORD>(purpose.size()),reinterpret_cast<BYTE*>(const_cast<char*>(purpose.constData()))},out{};
    auto* ep=purpose.isEmpty()?nullptr:&entropy;
    const BOOL ok=encrypt?CryptProtectData(&in,L"QtParentalControl vault",ep,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out)
        :CryptUnprotectData(&in,nullptr,ep,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out);
    if(!ok){error="DPAPI: код "+QString::number(GetLastError());return false;}
    const auto limit=encrypt?vaultMaxHandle:vaultMaxPlain;
    const bool valid=out.pbData&&out.cbData>0&&out.cbData<=static_cast<DWORD>(limit);
    if(valid)output=QByteArray(reinterpret_cast<const char*>(out.pbData),out.cbData);
    if(out.pbData){SecureZeroMemory(out.pbData,out.cbData);LocalFree(out.pbData);}
    if(!valid)error="DPAPI: неверный размер";
    return valid;
}
#elif defined(Q_OS_MACOS)
CFMutableDictionaryRef query(const QString& scope,const QByteArray& ref){
    const auto account=CFStringCreateWithBytes(kCFAllocatorDefault,
        reinterpret_cast<const UInt8*>(ref.constData()),ref.size(),kCFStringEncodingASCII,false);
    const auto service=scope=="server"?CFSTR("org.qtparentalcontrol.server.v1"):CFSTR("org.qtparentalcontrol.client.v1");
    auto q=CFDictionaryCreateMutable(kCFAllocatorDefault,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
    if(q&&account){
        CFDictionarySetValue(q,kSecClass,kSecClassGenericPassword);
        CFDictionarySetValue(q,kSecAttrService,service);CFDictionarySetValue(q,kSecAttrAccount,account);
    }else if(q){CFRelease(q);q=nullptr;}
    if(account)CFRelease(account);
    return q;
}
QString macError(OSStatus status){return "Keychain: код "+QString::number(status);}
#elif defined(Q_OS_ANDROID)
bool androidCall(const char* method,const QString& scope,const QByteArray& input,qsizetype limit,QByteArray& out,QString& error){
    const auto a=QJniObject::fromString(scope);
    const auto b=QJniObject::fromString(QString::fromLatin1(input.toBase64()));
    const auto result=QJniObject::callStaticObjectMethod("org/qtparentalcontrol/security/KeyVault",method,
        "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;",a.object<jstring>(),b.object<jstring>());
    if(!result.isValid()){error="Android Keystore: служба или ключ недоступны";return false;}
    const auto encoded=result.toString();
    if(encoded.size()>((limit+2)/3)*4){error="Android Keystore: неверный размер";return false;}
    out=QByteArray::fromBase64(encoded.toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
    if(out.isEmpty()||out.size()>limit){error="Android Keystore: ошибка защищённого контейнера";return false;}
    return true;
}
#elif defined(Q_OS_LINUX)
using Attrs=QMap<QString,QString>;
using Paths=QList<QDBusObjectPath>;
const QString busName="org.freedesktop.secrets";
const QString root="/org/freedesktop/secrets";
const QString serviceIface="org.freedesktop.Secret.Service";
const QString itemIface="org.freedesktop.Secret.Item";
const QString collectionIface="org.freedesktop.Secret.Collection";
Attrs attrs(const QString& scope,const QByteArray& ref){
    return {{"application","org.qtparentalcontrol"},{"scope",scope},{"reference",QString::fromLatin1(ref)}};
}
QDBusMessage call(const QString& path,const QString& iface,const QString& method,const QVariantList& args={}){
    auto msg=QDBusMessage::createMethodCall(busName,path,iface,method);msg.setArguments(args);
    return QDBusConnection::sessionBus().call(msg,QDBus::Block,5000);
}
bool replySize(const QDBusMessage& reply,int count,QString& error){
    if(reply.type()==QDBusMessage::ReplyMessage&&reply.arguments().size()==count)return true;
    error="Secret Service: операция недоступна; проверьте сеанс D-Bus и разблокируйте хранилище";
    return false;
}
bool objectPath(const QVariant& v,QDBusObjectPath& path){
    if(v.metaType()!=QMetaType::fromType<QDBusObjectPath>())return false;
    path=v.value<QDBusObjectPath>();return !path.path().isEmpty();
}
struct BusSession {
    QDBusObjectPath path;
    bool start(QString& err){
        static const auto registered=[] {qDBusRegisterMetaType<BusSecret>();qDBusRegisterMetaType<Attrs>();return true;}();
        Q_UNUSED(registered);
        auto r=call(root,serviceIface,"OpenSession",{QString("plain"),QVariant::fromValue(QDBusVariant(QString()))});
        if(!replySize(r,2,err)||!objectPath(r.arguments().at(1),path)||path.path()=="/"){
            err="Secret Service: не удалось открыть локальную сессию";return false;
        }return true;
    }
    ~BusSession(){if(!path.path().isEmpty()&&path.path()!="/")call(path.path(),"org.freedesktop.Secret.Session","Close");}
};
bool findItem(const QString& scope,const QByteArray& ref,QDBusObjectPath& found,bool missingOk,QString& err){
    qDBusRegisterMetaType<Attrs>();
    auto r=call(root,serviceIface,"SearchItems",{QVariant::fromValue(attrs(scope,ref))});
    if(!replySize(r,2,err)||r.signature()!="aoao"){err="Secret Service: неверный ответ поиска";return false;}
    const auto unlocked=qdbus_cast<Paths>(r.arguments().at(0));
    const auto locked=qdbus_cast<Paths>(r.arguments().at(1));
    if(unlocked.size()==1&&locked.isEmpty()){found=unlocked.front();if(found.path()!="/"&&!found.path().isEmpty())return true;err="Secret Service: неверная ссылка";return false;}
    if(unlocked.isEmpty()&&locked.isEmpty()&&missingOk){found=QDBusObjectPath("/");return true;}
    err=locked.isEmpty()?"Secret Service: запись отсутствует или неоднозначна":"Secret Service: хранилище заблокировано; разблокируйте его через рабочий стол";
    return false;
}
#endif

class NativeVault final:public Vault {
public:
    QString kind()const override{
#if defined(Q_OS_WIN)
        return "dpapi-user-v1";
#elif defined(Q_OS_MACOS)
        return "macos-keychain-v1";
#elif defined(Q_OS_ANDROID)
        return "android-keystore-v1";
#elif defined(Q_OS_LINUX)
        return "linux-secret-service-v1";
#else
        return "unsupported";
#endif
    }
    bool seal(const QString& scope,const QByteArray& plain,QByteArray& handle,QString& error)override{
        error.clear();handle.clear();
        if(!validScope(scope)||plain.isEmpty()||plain.size()>vaultMaxPlain){error="Недопустимый размер секрета";return false;}
#if defined(Q_OS_WIN)
        return dpapi(plain,"qpc-vault-v1/"+scope.toLatin1(),true,handle,error);
#elif defined(Q_OS_MACOS)
        auto ref=refId().toLatin1();auto q=query(scope,ref);
        auto data=CFDataCreate(kCFAllocatorDefault,reinterpret_cast<const UInt8*>(plain.constData()),plain.size());
        if(!q||!data){if(q)CFRelease(q);if(data)CFRelease(data);error="Keychain: нехватка памяти";return false;}
        CFDictionarySetValue(q,kSecValueData,data);
        const auto status=SecItemAdd(q,nullptr);CFRelease(data);CFRelease(q);
        if(status!=errSecSuccess){error=macError(status);return false;}handle=ref;return true;
#elif defined(Q_OS_ANDROID)
        return androidCall("seal",scope,plain,vaultMaxHandle,handle,error);
#elif defined(Q_OS_LINUX)
        BusSession session;if(!session.start(error))return false;
        auto alias=call(root,serviceIface,"ReadAlias",{QString("default")});
        QDBusObjectPath collection;
        if(!replySize(alias,1,error)||!objectPath(alias.arguments().front(),collection)||collection.path()=="/"){
            error="Secret Service: отсутствует коллекция default";return false;
        }
        const auto ref=refId().toLatin1();
        QVariantMap properties{{"org.freedesktop.Secret.Item.Label",QString("QtParentalControl "+scope)},
            {"org.freedesktop.Secret.Item.Attributes",QVariant::fromValue(attrs(scope,ref))}};
        const BusSecret secret{session.path,{},plain,"application/octet-stream"};
        auto r=call(collection.path(),collectionIface,"CreateItem",{properties,QVariant::fromValue(secret),false});
        QDBusObjectPath item,prompt;
        if(!replySize(r,2,error)||!objectPath(r.arguments().at(0),item)||!objectPath(r.arguments().at(1),prompt)
            ||item.path()=="/"||prompt.path()!="/"){
            error="Secret Service: не удалось создать запись; разблокируйте коллекцию default";return false;
        }
        handle=ref;return true;
#else
        error="Защищённое хранилище не поддерживается";return false;
#endif
    }
    bool open(const QString& scope,const QByteArray& handle,QByteArray& plain,QString& error)override{
        error.clear();plain.clear();
        if(!validScope(scope)||handle.isEmpty()||handle.size()>vaultMaxHandle){error="Недопустимая ссылка на секрет";return false;}
#if defined(Q_OS_WIN)
        return dpapi(handle,"qpc-vault-v1/"+scope.toLatin1(),false,plain,error);
#elif defined(Q_OS_MACOS)
        if(!validRef(handle)){error="Keychain: неверная ссылка";return false;}
        auto q=query(scope,handle);if(!q){error="Keychain: ошибка создания запроса";return false;}
        CFDictionarySetValue(q,kSecReturnData,kCFBooleanTrue);
        CFDictionarySetValue(q,kSecMatchLimit,kSecMatchLimitOne);
        CFTypeRef result=nullptr;auto status=SecItemCopyMatching(q,&result);CFRelease(q);
        if(status==errSecSuccess&&result&&CFGetTypeID(result)==CFDataGetTypeID()){
            const auto data=static_cast<CFDataRef>(result);const auto size=CFDataGetLength(data);
            if(size>0&&size<=vaultMaxPlain)plain=QByteArray(reinterpret_cast<const char*>(CFDataGetBytePtr(data)),size);
        }
        if(result)CFRelease(result);
        if(plain.isEmpty()){error=macError(status);return false;}return true;
#elif defined(Q_OS_ANDROID)
        return androidCall("open",scope,handle,vaultMaxPlain,plain,error);
#elif defined(Q_OS_LINUX)
        if(!validRef(handle)){error="Secret Service: неверная ссылка";return false;}
        BusSession session;if(!session.start(error))return false;
        QDBusObjectPath item;if(!findItem(scope,handle,item,false,error))return false;
        auto r=call(item.path(),itemIface,"GetSecret",{QVariant::fromValue(session.path)});
        if(!replySize(r,1,error))return false;
        auto secret=qdbus_cast<BusSecret>(r.arguments().front());
        if(secret.session.path()!=session.path.path()||!secret.parameters.isEmpty()||secret.value.isEmpty()||secret.value.size()>vaultMaxPlain){
            error="Secret Service: недопустимый ответ";return false;
        }
        plain=secret.value;return true;
#else
        error="Защищённое хранилище не поддерживается";return false;
#endif
    }
    bool retire(const QString& scope,const QByteArray& handle,QString& error)override{
        error.clear();
#if defined(Q_OS_MACOS)
        if(!validScope(scope)||!validRef(handle)){error="Keychain: неверная ссылка";return false;}
        auto q=query(scope,handle);if(!q){error="Keychain: ошибка создания запроса";return false;}
        auto status=SecItemDelete(q);CFRelease(q);
        if(status!=errSecSuccess&&status!=errSecItemNotFound){error=macError(status);return false;}return true;
#elif defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
        if(!validScope(scope)||!validRef(handle)){error="Secret Service: неверная ссылка";return false;}
        QDBusObjectPath item;if(!findItem(scope,handle,item,true,error))return false;
        if(item.path()=="/")return true;
        auto r=call(item.path(),itemIface,"Delete");QDBusObjectPath prompt;
        if(!replySize(r,1,error)||!objectPath(r.arguments().front(),prompt)||prompt.path()!="/"){
            error="Secret Service: не удалось удалить старую запись";return false;
        }return true;
#else
        // DPAPI/Android handle is itself the encrypted blob; nothing external to delete.
        Q_UNUSED(scope);Q_UNUSED(handle);return true;
#endif
    }
    bool openLegacyDpapi(const QByteArray& blob,QByteArray& plain,QString& error)override{
#ifdef Q_OS_WIN
        if(blob.isEmpty()||blob.size()>16384){error="DPAPI: недопустимый старый контейнер";return false;}
        return dpapi(blob,{},false,plain,error);
#else
        return Vault::openLegacyDpapi(blob,plain,error);
#endif
    }
};
}
Vault& platformVault(){static NativeVault vault;return vault;}
}
