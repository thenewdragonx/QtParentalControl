#include "system_actions.hpp"
#include <QProcess>
#include <QTimer>
#include <memory>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
namespace qpc {
void SystemActions::command(QString program,QStringList args,QString action){
    auto* p=new QProcess(this);
    struct State {bool reported=false;QByteArray diagnostic;};
    auto state=std::make_shared<State>();
    p->setProcessChannelMode(QProcess::MergedChannels);
    auto collect=[p,state]{
        const auto chunk=p->readAll();
        if(state->diagnostic.size()<512)state->diagnostic+=chunk.left(512-state->diagnostic.size());
    };
    auto finish=[this,p,state,action,collect](bool success,QString reason){
        if(state->reported)return;
        state->reported=true;collect();
        auto detail=QString::fromLocal8Bit(state->diagnostic).simplified();
        if(!success&&!detail.isEmpty())reason+=": "+detail;
        report_(success,action+": "+reason);p->deleteLater();
    };
    connect(p,&QProcess::readyRead,this,collect);
    connect(p,&QProcess::errorOccurred,this,[p,finish](QProcess::ProcessError error){
        if(error==QProcess::FailedToStart)finish(false,p->errorString());
    });
    connect(p,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[finish](int code,QProcess::ExitStatus result){
        const bool success=code==0&&result==QProcess::NormalExit;
        finish(success,success?QString("запрос принят, результат зависит от ОС"):QString("ошибка, код ")+QString::number(code));
    });
    // Do not silently retry a possibly accepted system request.
    QTimer::singleShot(10000,p,[p,state,finish]{
        if(state->reported)return;
        if(p->state()!=QProcess::NotRunning)p->kill();
        finish(false,"тайм-аут системной команды; фактическое состояние неизвестно");
    });
    p->start(program,args);
}
void SystemActions::requestLock(){
#ifdef Q_OS_WIN
    if(LockWorkStation())report_(true,"Запрос блокировки Windows принят; результат зависит от ОС");
    else report_(false,"Блокировка Windows: код "+QString::number(GetLastError()));
#elif defined(Q_OS_MACOS)
    command("/usr/bin/pmset",{"displaysleepnow"},"Сон дисплея (пароль зависит от настроек macOS)");
#else
    command("/usr/bin/loginctl",{"lock-session"},"Блокировка сеанса");
#endif
}
void SystemActions::requestPoweroff(){
#ifdef Q_OS_WIN
    command("shutdown.exe",{"/s","/t","0"},"Выключение");
#elif defined(Q_OS_MACOS)
    command("/sbin/shutdown",{"-h","now"},"Выключение");
#else
    command("/usr/bin/systemctl",{"poweroff"},"Выключение");
#endif
}
}
