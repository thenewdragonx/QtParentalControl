#pragma once
#include "../vault.hpp"
#include <QMap>
#include <QPair>
// Test-only store: no native credentials are created and it never ships as
// a production fallback. Inject it explicitly into storage/roster tests.
class MockVault final:public qpc::Vault {
public:
    QMap<QByteArray,QPair<QString,QByteArray>> items;
    int counter=0,retired=0;
    bool failSeal=false,failOpen=false,failRetire=false;
    QString kind()const override{return "mock-test-only";}
    bool seal(const QString& scope,const QByteArray& plain,QByteArray& out,QString& e)override{
        if(failSeal){e="mock seal failure";return false;}
        out="test-slot-"+QByteArray::number(++counter);items.insert(out,qMakePair(scope,plain));return true;
    }
    bool open(const QString& scope,const QByteArray& handle,QByteArray& out,QString& e)override{
        if(failOpen||!items.contains(handle)||items.value(handle).first!=scope){e="mock open failure";return false;}
        out=items.value(handle).second;return true;
    }
    bool retire(const QString& scope,const QByteArray& handle,QString& e)override{
        if(failRetire){e="mock retire failure";return false;}
        if(items.contains(handle)&&items.value(handle).first!=scope){e="scope mismatch";return false;}
        ++retired;items.remove(handle);return true;
    }
};
