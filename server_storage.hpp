#pragma once
#include "auth.hpp"
#include "time_state.hpp"
#include "vault.hpp"
#include <QSettings>

namespace qpc {
class ServerStorage {
    QSettings& settings_;
    Vault& vault_;
    QByteArray sealed_, currentKey_;
    QString error_,warning_;
    bool legacy_=false;
public:
    explicit ServerStorage(QSettings& s,Vault& vault=platformVault()):settings_(s),vault_(vault){}
    struct Loaded {
        QByteArray key;
        std::optional<Snapshot> snapshot;
        bool damagedSnapshot=false;
        bool migrated=false;
        QString error;
    };
    Loaded load(qint64 wall);
    bool save(const QByteArray& key,const Snapshot& snap);
    QString protectionName() const {return vault_.kind();}
    QString errorString()const{return error_;}
    QString warningString()const{return warning_;}
};
}
