#include "../vault.hpp"
#include <QCoreApplication>
#include <QUuid>
#include <iostream>
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    // Explicitly opt-in, touches only a unique synthetic entry, never application settings.
    auto& vault=qpc::platformVault();
    QByteArray data=QUuid::createUuid().toByteArray(),handle,out;
    QString error;
    if(!vault.seal("client",data,handle,error)){std::cerr<<error.toStdString()<<'\n';return 1;}
    const bool ok=vault.open("client",handle,out,error)&&out==data;
    QString crossError;QByteArray crossed;
    const bool scopeOk=!vault.open("server",handle,crossed,crossError);
    QString cleanupError;const bool cleaned=vault.retire("client",handle,cleanupError);
    if(!ok||!scopeOk||!cleaned){
        std::cerr<<"native check failed: "<<error.toStdString()<<" "<<cleanupError.toStdString()<<'\n';return 1;
    }
    std::cout<<"Native vault roundtrip/scope/retirement: PASS\n";
}
