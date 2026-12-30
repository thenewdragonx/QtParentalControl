#pragma once
#include "serial_worker.hpp"
#include "roster.hpp"

namespace qpc {
struct StorageResult {
    bool ok=false,durable=false;
    QString error,warning;
};
struct RosterResult : StorageResult {
    QMap<QString,PairingRecord> entries;
    bool writable=false;
};
struct RosterWorkerState {
    std::unique_ptr<QSettings> settings;
    Roster roster;
    void resetSettings(){
        settings=std::make_unique<QSettings>("QtParentalControl","Client");
        settings->setAtomicSyncRequired(true);
    }
    RosterResult result(bool ok) const {
        RosterResult r;r.ok=ok;r.durable=ok&&settings->status()==QSettings::NoError;r.error=roster.errorString();r.warning=roster.warningString();
        r.entries=roster.entries();r.writable=roster.writable();return r;
    }
};
class AsyncRoster {
    SerialWorker<RosterWorkerState> worker_;
public:
    bool busy()const{return worker_.busy();}
    template<class Done> bool load(Done done){
        return worker_.submit([](auto& s){s.resetSettings();return s.result(s.roster.load(*s.settings));},std::move(done));
    }
    template<class Done> bool pair(Announcement msg,QByteArray key,Done done){
        return worker_.submit([msg=std::move(msg),key=std::move(key)](auto& s){
            if(!s.settings){RosterResult r;r.error="Сначала загрузите список";return r;}
            return s.result(s.roster.pair(*s.settings,msg,key));},std::move(done));
    }
    template<class Done> bool setLimit(QString id,int seconds,Done done){
        return worker_.submit([id=std::move(id),seconds](auto& s){
            if(!s.settings){RosterResult r;r.error="Сначала загрузите список";return r;}
            return s.result(s.roster.setLimit(*s.settings,id,seconds));},std::move(done));
    }
    template<class Done> bool remove(QString id,Done done){
        return worker_.submit([id=std::move(id)](auto& s){if(!s.settings){RosterResult r;r.error="Сначала загрузите список";return r;}
            return s.result(s.roster.remove(*s.settings,id));},std::move(done));
    }
    void close(){worker_.close();}
};

}
