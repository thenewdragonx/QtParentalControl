#pragma once
#include "discovery.hpp"
#include "vault.hpp"
#include "client_state.hpp"
#include <QMap>
#include <QSettings>

namespace qpc {
struct PairingRecord {
    QString id,name;
    QByteArray key;
    int limitSeconds=defaultClientLimit;
    QString kind="unknown";
};
class Roster {
    Vault& vault_;
    QMap<QString,PairingRecord> entries_;
    QByteArray handle_;
    bool writable_=false;
    QString error_,warning_;
    bool commit(QSettings& settings,const QMap<QString,PairingRecord>& replacement);
public:
    explicit Roster(Vault& vault=platformVault()):vault_(vault){}
    bool load(QSettings& settings);
    bool writable() const {return writable_;}
    QString errorString() const{return error_;}
    QString warningString() const{return warning_;}
    const QMap<QString,PairingRecord>& entries() const {return entries_;}
    bool pair(QSettings& settings,const Announcement& msg,const QByteArray& explicitKey);
    bool remove(QSettings& settings,const QString& id);
    bool setLimit(QSettings& settings,const QString& id,int seconds);
    bool keyUsedByOther(const QByteArray& key,const QString& id) const;
};
}
