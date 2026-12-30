#pragma once
#include <QByteArray>
#include <QString>
namespace qpc {
inline constexpr qsizetype vaultMaxPlain=131072;
inline constexpr qsizetype vaultMaxHandle=262144;

// Handle: opaque encrypted blob (DPAPI/Android) or a random reference
// (Keychain/Secret Service). No plaintext fallback in production.
class Vault {
public:
    virtual ~Vault()=default;
    virtual QString kind() const=0;
    virtual bool seal(const QString& scope,const QByteArray& plain,QByteArray& handle,QString& error)=0;
    virtual bool open(const QString& scope,const QByteArray& handle,QByteArray& plain,QString& error)=0;
    virtual bool retire(const QString& scope,const QByteArray& handle,QString& error)=0;
    virtual bool openLegacyDpapi(const QByteArray&,QByteArray&,QString& error){
        error="Старый ключ DPAPI доступен только в исходном профиле Windows";return false;
    }
};
Vault& platformVault();
}
