// Отдельный Android APK: QPC5, напоминания и явно выбранная политика игр.
#include "async_server_storage.hpp"
#include "reminder_network.hpp"
#include "android_cadence.hpp"
#include "local_control.hpp"
#include "managed_policy.hpp"
#include "network.hpp"
#include <QtWidgets>
#include <QFutureWatcher>
#include <QJniObject>
#include <QCoreApplication>
#include <QLocalServer>
#include <QLocalSocket>
#include <QNetworkInterface>
#include <QElapsedTimer>
#include <QSet>

namespace {
using namespace qpc;
constexpr auto bridge="org/qtparentalcontrol/server/ServerBridge";
constexpr auto javaPolicy="org/qtparentalcontrol/server/ManagedPolicy";
constexpr auto javaService="org/qtparentalcontrol/server/ReminderAndroidService";
QString contextCall(const char* method,const char* target=bridge){
    auto context=QNativeInterface::QAndroidApplication::context();
    if(!context.isValid())return {};
    return QJniObject::callStaticObjectMethod(target,method,
        "(Landroid/content/Context;)Ljava/lang/String;",context.object()).toString();
}
QString profilePath(){
    const QString files=contextCall("filesDir");
    return files.isEmpty()?QString{}:QDir(files).filePath("qpc");
}
QString socketPath(const QString& dir){return QDir(dir).filePath("control.sock");}
qint64 wall(){return QDateTime::currentMSecsSinceEpoch();}
struct ClockReading {
    Timer::Clock::time_point raw;
    qint64 utc;
    std::optional<std::int64_t> boot;
};
ClockReading readClock(){
    // Android monotonic time includes deep sleep. Zero/invalid JNI results
    // are not treated as valid evidence (fallback in ElapsedClock).
    const auto boot=QJniObject::callStaticMethod<jlong>("android/os/SystemClock","elapsedRealtime","()J");
    return {Timer::Clock::now(),wall(),validBootReading(static_cast<std::int64_t>(boot))};
}
QString phaseName(ServicePhase p){
    switch(p){
    case ServicePhase::WaitingForeground:return "Ожидание разрешений";
    case ServicePhase::Loading:return "Загрузка настроек";
    case ServicePhase::StartingNetwork:return "Подключение сети";
    case ServicePhase::Online:return "В локальной сети";
    case ServicePhase::Offline:return "Без сети — локальный таймер";
    case ServicePhase::Faulted:return "Ошибка запуска";
    case ServicePhase::Stopping:return "Остановка";
    default:return "Остановлено";
    }
}
QString timerName(int state){
    switch(state){
    case Timer::Running:return "Разрешённое время";
    case Timer::Locked:return "Перерыв";
    case Timer::Expired:return "Время закончилось";
    default:return "Ожидание команды";
    }
}
QString durationText(int seconds){
    return QString("%1:%2:%3").arg(seconds/3600,2,10,QChar('0'))
        .arg((seconds/60)%60,2,10,QChar('0')).arg(seconds%60,2,10,QChar('0'));
}
QString clockText(ClockMode mode,ScreenStatus sample,int state){
    if(mode==ClockMode::Session)return "Время сеанса";
    if(state!=Timer::Running)return "Активный экран";
    switch(sample){
        case ScreenStatus::Counting:return "Активный экран · отсчёт";
        case ScreenStatus::Paused:return "Активный экран · пауза";
        default:return "Активный экран · нет надёжного наблюдения";
    }
}
struct AndroidPort final:ReminderPort{
    std::optional<ScreenSample> screenSample()const{
        const auto sample=QJniObject::callStaticObjectMethod(javaService,"screenSample","()Ljava/lang/String;").toString().toLatin1();
        return parseScreenSample(view(sample));
    }
    bool ready()const{return QJniObject::callStaticMethod<jboolean>(javaService,"ready","()Z");}
    bool shouldStop()const{return QJniObject::callStaticMethod<jboolean>(javaService,"shouldStop","()Z");}
    void showBreak()override{QJniObject::callStaticMethod<void>(javaService,"showBreak","()V");}
    void clearBreak()override{QJniObject::callStaticMethod<void>(javaService,"clearBreak","()V");}
    void publish(const QString& s){
        const auto text=QJniObject::fromString(s);
        QJniObject::callStaticMethod<void>(javaService,"publish","(Ljava/lang/String;)V",text.object());
    }
    void finish(){QJniObject::callStaticMethod<void>(javaService,"finishService","()V");}
};
struct AndroidPolicyPort final:ManagedPort{
    int begin(){
        const auto context=QNativeInterface::QAndroidApplication::context();
        if(!context.isValid())return 3;
        return QJniObject::callStaticMethod<jint>(javaPolicy,"begin",
            "(Landroid/content/Context;)I",context.object());
    }
    bool apply(bool restricted)override{
        return QJniObject::callStaticMethod<jboolean>(javaPolicy,"apply","(Z)Z",jboolean(restricted));
    }
    bool check(bool restricted)override{
        return QJniObject::callStaticMethod<jboolean>(javaPolicy,"check","(Z)Z",jboolean(restricted));
    }
    bool end()override{return QJniObject::callStaticMethod<jboolean>(javaPolicy,"end","()Z");}
};
QString policyText(ManagedState s){
    switch(s){
    case ManagedState::Waiting:return "Выбраны игры; ждём новой команды родителя";
    case ManagedState::Ready:return "Политика игр готова";
    case ManagedState::Applied:return "Выбранные игры ограничены";
    case ManagedState::Fault:return "Ошибка политики: проверьте локальное снятие ограничений";
    default:return "Только напоминания";
    }
}
struct Lan {
    QHostAddress local,broadcast;
    bool operator==(const Lan&)const=default;
    bool valid()const{return local.protocol()==QAbstractSocket::IPv4Protocol
        &&broadcast.protocol()==QAbstractSocket::IPv4Protocol&&!local.isNull()
        &&!broadcast.isNull()&&local!=broadcast;}
};
Lan selectedLan(){
    const QHostAddress ip(contextCall("lanAddress"));
    if(ip.protocol()!=QAbstractSocket::IPv4Protocol||ip.isLoopback()||ip.isNull())return {};
    for(const auto& iface:QNetworkInterface::allInterfaces()){
        if(!(iface.flags()&QNetworkInterface::IsUp)||!(iface.flags()&QNetworkInterface::IsRunning))continue;
        for(const auto& entry:iface.addressEntries()){
            if(entry.ip()!=ip)continue;
            auto broadcast=entry.broadcast();
            if(broadcast.isNull()&&entry.prefixLength()>0&&entry.prefixLength()<31)
                broadcast=QHostAddress(ip.toIPv4Address()|~entry.netmask().toIPv4Address());
            Lan result{ip,broadcast};if(result.valid())return result;
        }
    }
    return {};
}
class Host final:public QObject {
    AndroidPort platform_;
    ReminderService service_;
    AndroidPolicyPort policyPort_;
    ManagedPolicy policy_;
    QTimer tick_;
    QElapsedTimer elapsed_;
    ResumeProbe resume_;
    QLocalServer ipc_;
    QSet<QLocalSocket*> peers_;
    std::unique_ptr<QLockFile> lock_;
    std::unique_ptr<AsyncServerStore> store_;
    std::unique_ptr<CommandServer> tcp_;
    std::unique_ptr<QUdpSocket> udp_;
    Lan lan_;
    ServiceTicket onlineTicket_{};
    QString profile_,id_,diagnostic_,lastPublished_;
    QByteArray key_;
    qint64 retryAt_=0,announceAt_=0,publishAt_=0,checkLanAt_=0,checkPolicyAt_=0;
    int retryDelay_=0;
    bool stopping_=false,rotating_=false,stopPending_=false,modePending_=false;
    bool canPair()const{
        return !stopping_&&!stopPending_&&!rotating_&&!modePending_&&service_.state(wall()).has_value()
            &&validId(id_)&&wire::hex64(view(key_));
    }
    void closeNetwork(){
        if(tcp_)tcp_->close();
        tcp_.reset();udp_.reset();lan_={};
    }
    void offline(){
        if(service_.phase()==ServicePhase::Online)service_.networkLost(onlineTicket_);
        else if(service_.phase()==ServicePhase::StartingNetwork)service_.networkResult(service_.ticket(),false);
        closeNetwork();retryDelay_=androidLanRetryMs(retryDelay_);retryAt_=elapsed_.elapsed()+retryDelay_;
    }
    void resetNetworkDeadlines(){
        // On resume (or a long event-loop stall) old listener callbacks and
        // network addresses should not be reused. Keep the local timer alive.
        if(service_.phase()==ServicePhase::Online||service_.phase()==ServicePhase::StartingNetwork)offline();
        retryDelay_=0;retryAt_=0;checkLanAt_=0;announceAt_=0;
        publishAt_=0;checkPolicyAt_=0;
    }
    void updateCadence(){
        if(stopping_||stopPending_)return;
        const auto next=androidTickMs(service_.phase(),service_.state(wall()),service_.screenStatus(),service_.writeState());
        if(tick_.interval()!=next||!tick_.isActive()){
            tick_.stop();
            tick_.setTimerType(next==500?Qt::PreciseTimer:Qt::CoarseTimer);
            tick_.start(next);
        }
    }
    std::optional<ScreenSample> screenSample()const{
        const auto state=service_.state(wall());
        if(!state||state->clockMode!=ClockMode::ActiveScreen||state->state!=Timer::Running)return {};
        return platform_.screenSample();
    }
    void modeWriteResult(){
        if(!modePending_)return;
        const auto state=service_.writeState();
        if(state==WriteState::Committed){
            modePending_=false;retryAt_=0;retryDelay_=0;checkLanAt_=0;diagnostic_="Режим времени сохранён.";
        }else if(state==WriteState::Failed){
            diagnostic_="Режим времени не сохранён. Сеть отключена до успешного повтора записи.";
        }
    }
    void pump(){
        if(!store_||rotating_||stopping_)return;
        auto write=service_.takeWrite();if(!write)return;
        const auto generation=write->generation,revision=write->job.revision;
        if(!store_->save(write->job.value,[this,generation,revision](StorageResult r){
            if(stopping_)return;
            const bool ok=r.ok&&r.durable;
            if(!service_.completeWrite(generation,revision,ok,Timer::Clock::now()))return;
            if(!ok)diagnostic_="Снимок таймера не сохранён; ожидается повтор.";
            else if(service_.writeState()==WriteState::Committed&&!modePending_
                &&(diagnostic_.startsWith("Снимок таймера не сохранён")||diagnostic_.startsWith("Очередь сохранения недоступна")))
                diagnostic_="Сохранение таймера восстановлено.";
            modeWriteResult();pump();updateCadence();
        })){
            service_.completeWrite(generation,revision,false,Timer::Clock::now());
            diagnostic_="Очередь сохранения недоступна.";modeWriteResult();
        }
    }
    bool reconcilePolicy(bool command){
        auto snap=service_.state(wall());
        if(!snap)return false;
        return policy_.reconcile(snap->state,command,policyPort_);
    }
    void networkTick(){
        if(rotating_||stopPending_||!canPair())return;
        const auto now=elapsed_.elapsed();
        if(service_.phase()==ServicePhase::Offline&&now>=retryAt_)service_.retryNetwork();
        if(service_.phase()!=ServicePhase::StartingNetwork&&service_.phase()!=ServicePhase::Online)return;
        if(now<checkLanAt_)return;
        checkLanAt_=now+2000;
        const Lan candidate=selectedLan();
        if(service_.phase()==ServicePhase::Online&&candidate!=lan_)offline();
        if(service_.phase()==ServicePhase::StartingNetwork){
            if(!candidate.valid()){offline();return;}
            tcp_=std::make_unique<CommandServer>(id_,key_,[this](const Action& a){
                const auto reading=readClock();
                if(!canPair()||!platform_.ready()||(a.lock&&policy_.state()==ManagedState::Fault)||!service_.command(onlineTicket_,a.lock,a.seconds,
                    reading.raw,reading.utc,platform_,screenSample(),reading.boot))return false;
                const bool policyOk=reconcilePolicy(true);
                pump();updateCadence();announceAt_=0;
                // QPC5 ACK only when the requested policy transition was accepted.
                // Timer state can have changed even when Android rejected a policy.
                return policyOk;
            },policy_.configured());
            udp_=std::make_unique<QUdpSocket>();
            if(!tcp_->listen(candidate.local)||!udp_->bind(candidate.local,quint16(0))){
                offline();return;
            }
            lan_=candidate;
            service_.networkResult(service_.ticket(),true);
            onlineTicket_=service_.ticket();announceAt_=0;retryDelay_=0;retryAt_=0;
        }
        if(service_.phase()==ServicePhase::Online&&now>=announceAt_){
            announceAt_=now+2000;
            auto info=reminderDeviceInfo(service_,onlineTicket_,id_,"Android — родительский контроль",wall());
            if(info){
                // Keep reminder marker for legacy clients; newer clients use
                // these additional signed capability/status markers.
                if(policy_.configured()){
                    info->capabilities.removeAll("lock");info->capabilities.removeAll("start");
                    info->capabilities.append("app-policy");
                    info->capabilities.append("game-start");
                    if(policy_.state()!=ManagedState::Fault)info->capabilities.append("game-lock");
                }
                if(policy_.state()==ManagedState::Applied)info->capabilities.append("apps-suspended");
                if(policy_.state()==ManagedState::Fault){
                    info->capabilities.append("policy-error");
                }
                if(policy_.state()==ManagedState::Waiting)info->capabilities.append("policy-wait");
                const auto data=makeAnnouncement(*info,key_);
                if(data.isEmpty()||udp_->writeDatagram(data,lan_.broadcast,discoveryPort)!=data.size()){
                    offline();
                }
            }
        }
    }
    QJsonObject status()const{
        QJsonObject out{{"ok",true},{"phase",phaseName(service_.phase())},
            {"message",diagnostic_},{"id",id_},{"ip",lan_.local.toString()},
            {"keyReady",canPair()},{"canRotate",canPair()},{"policy",policyText(policy_.state())}};
        if(auto s=service_.state(wall())){
            out["state"]=timerName(s->state);
            out["remaining"]=int((s->leftMs+999)/1000);
            out["clock"]=clockText(s->clockMode,service_.screenStatus(),s->state);
            out["screenMode"]=s->clockMode==ClockMode::ActiveScreen;
            out["canMode"]=canPair()&&service_.canChangeClockMode();
            out["storage"]=service_.writeState()==WriteState::Failed?"Ошибка записи; ожидается повтор.":
                service_.writeState()==WriteState::Pending?"Сохранение…":"Снимок сохранён.";
        }
        return out;
    }
    QJsonObject rotate(){
        if(!canPair()||!store_)return {{"ok",false},{"message","Ключ пока недоступен."}};
        const auto reading=readClock();
        service_.tick(reading.raw,reading.utc,platform_,screenSample(),reading.boot);
        const auto snapshot=service_.state(reading.utc);
        if(!snapshot||!validSnapshot(*snapshot))return {{"ok",false},{"message","Недопустимое состояние таймера."}};
        rotating_=true;offline();const auto next=randomKey();
        if(!store_->rotate(next,*snapshot,[this,next](StorageResult r){
            if(stopping_)return;
            rotating_=false;
            if(r.ok&&r.durable){key_=next;diagnostic_="Ключ заменён. Сопрягите клиент заново.";}
            else {diagnostic_="Не подтверждена запись ключа. Сеть отключена; остановите и перезапустите службу.";key_.fill('\0');key_.clear();}
            retryAt_=0;retryDelay_=0;checkLanAt_=0;pump();updateCadence();
        })){
            rotating_=false;return {{"ok",false},{"message","Очередь хранилища занята."}};
        }
        return {{"ok",true},{"message","Смена ключа начата. Дождитесь результата."}};
    }
    QJsonObject changeMode(ClockMode mode){
        if(!canPair()||!service_.canChangeClockMode())
            return {{"ok",false},{"message","Режим можно изменить между сеансами, когда профиль доступен."}};
        if(service_.clockMode()==mode)return {{"ok",true},{"message","Режим уже выбран."}};
        if(!service_.setClockMode(mode,wall()))
            return {{"ok",false},{"message","Не удалось изменить режим."}};
        modePending_=true;offline();
        diagnostic_="Сохранение режима времени…";pump();
        return {{"ok",true},{"message","Запись режима начата. Дождитесь подтверждения."}};
    }
    QJsonObject handle(LocalCommand command){
        if(stopPending_&&command!=LocalCommand::Status)return {{"ok",false},{"message","Служба останавливается."}};
        switch(command){
        case LocalCommand::Status:return status();
        case LocalCommand::Pair:
            if(canPair())return {{"ok",true},{"key",QString::fromLatin1(key_)}};
            return {{"ok",false},{"message","Ключ пока недоступен."}};
        case LocalCommand::Rotate:return rotate();
        case LocalCommand::ModeSession:return changeMode(ClockMode::Session);
        case LocalCommand::ModeScreen:return changeMode(ClockMode::ActiveScreen);
        case LocalCommand::Stop:
            stopPending_=true;
            QTimer::singleShot(100,this,[this]{stop();});
            return {{"ok",true},{"message","Остановка службы…"}};
        }
        return {{"ok",false}};
    }
    void accept(){
        while(auto* socket=ipc_.nextPendingConnection()){
            if(peers_.size()>=8){socket->abort();socket->deleteLater();continue;}
            peers_.insert(socket);socket->setReadBufferSize(maxLocalCommand+1);
            auto frame=std::make_shared<LocalRequestFrame>();
            connect(socket,&QLocalSocket::disconnected,this,[this,socket]{
                peers_.remove(socket);socket->deleteLater();
            });
            auto read=[this,socket,frame]{
                const auto data=socket->readAll();
                const auto result=frame->append(view(data));
                if(result==LocalResult::Invalid){socket->abort();return;}
                if(result!=LocalResult::Complete)return;
                auto reply=QJsonDocument(handle(*frame->command())).toJson(QJsonDocument::Compact)+'\n';
                if(reply.size()>qsizetype(maxLocalReply)){socket->abort();return;}
                socket->write(reply);socket->disconnectFromServer();
            };
            connect(socket,&QLocalSocket::readyRead,this,read);
            QTimer::singleShot(2000,socket,[socket]{socket->abort();});
            if(socket->bytesAvailable())read();
        }
    }
    void begin(){
        auto t=service_.begin(true);if(!t)return;
        service_.foregroundResult(*t,true);
        profile_=profilePath();
        if(profile_.isEmpty()||!QDir().mkpath(profile_)||
            !QFile::setPermissions(profile_,QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner)){
            platform_.publish("Недоступен закрытый каталог настроек.");stop();return;
        }
        lock_=std::make_unique<QLockFile>(QDir(profile_).filePath("server.lock"));
        lock_->setStaleLockTime(0);
        if(!lock_->tryLock(0)){platform_.publish("Профиль уже открыт.");stop();return;}
        const auto path=socketPath(profile_);
        QLocalServer::removeServer(path);
        ipc_.setSocketOptions(QLocalServer::UserAccessOption);
        ipc_.setMaxPendingConnections(8);
        if(!ipc_.listen(path)){platform_.publish("Недоступен локальный канал управления.");stop();return;}
        connect(&ipc_,&QLocalServer::newConnection,this,[this]{accept();});
        policy_.begin(policyPort_.begin());
        store_=std::make_unique<AsyncServerStore>();
        const auto ticket=service_.ticket();
        if(!store_->init([this,ticket](ServerInit r){
            if(stopping_||stopPending_)return;
            const bool ok=r.ok&&r.durable&&validId(r.id)&&wire::hex64(view(r.key));
            if(ok){id_=r.id;key_=r.key;}
            else diagnostic_="Не удалось открыть или сохранить защищённый профиль.";
            const auto reading=readClock();
            service_.storageResult(ticket,ok,reading.raw,reading.utc,r.snapshot,false,reading.boot);
            if(service_.phase()==ServicePhase::Faulted&&diagnostic_.isEmpty())diagnostic_="Снимок таймера недопустим.";
            pump();updateCadence();
        },true)){
            diagnostic_="Недоступна очередь загрузки.";
            service_.storageResult(ticket,false,Timer::Clock::now(),wall());
        }
    }
    void step(){
        if(stopPending_)return;
        if(platform_.shouldStop()){stop();return;}
        if(service_.phase()==ServicePhase::Stopped){
            if(platform_.ready())begin();
            else if(elapsed_.elapsed()>10000)stop();
            return;
        }
        const auto reading=readClock();
        const auto now=elapsed_.elapsed();
        if(resume_.observe(now,reading.boot))resetNetworkDeadlines();
        service_.tick(reading.raw,reading.utc,platform_,screenSample(),reading.boot);pump();
        if(service_.state(wall())){
            reconcilePolicy(false);
            if(now>=checkPolicyAt_){policy_.verify(policyPort_);checkPolicyAt_=now+5000;}
        }
        networkTick();
        const auto s=service_.state(wall());
        const auto state=s?timerName(s->state):phaseName(service_.phase());
        // Обновление времени без слишком частого перепоказа уведомления.
        const auto label=phaseName(service_.phase())+" · "+state
            +(s?" · "+durationText(int((s->leftMs+999)/1000)):QString{})
            +" · "+policyText(policy_.state())
            +(s?" · "+clockText(s->clockMode,service_.screenStatus(),s->state):QString{})
            +(diagnostic_.isEmpty()?QString{}:" · "+diagnostic_);
        if(now>=publishAt_&&label!=lastPublished_){
            platform_.publish(label);lastPublished_=label;publishAt_=now+3000;
        }
        updateCadence();
    }
public:
    Host(){
        elapsed_.start();
        connect(&tick_,&QTimer::timeout,this,[this]{step();});
        tick_.setTimerType(Qt::PreciseTimer);tick_.start(500);
    }
    void stop(bool quit=true){
        if(stopping_)return;
        stopping_=true;tick_.stop();closeNetwork();
        // Release before potentially slow timer storage flush.
        const bool released=policy_.stop(policyPort_);
        if(!released)platform_.publish("Не удалось подтвердить снятие ограничений. Откройте сервер и выберите локальное восстановление.");
        ipc_.close();
        const auto peers=peers_;for(auto* peer:peers)peer->abort();
        const auto reading=readClock();
        if(auto end=service_.requestStop(reading.raw,reading.utc,screenSample(),reading.boot)){
            if(store_){
                if(end->finalSnapshot&&validSnapshot(*end->finalSnapshot)){
                    const auto result=store_->finish(*end->finalSnapshot);
                    if(!result.durable)qWarning().noquote()<<"Ошибка финального сохранения таймера:"<<result.error<<result.warning;
                }
                else store_->close();
                store_.reset();
            }
            service_.stopped(end->ticket);
        }
        if(lock_&&lock_->isLocked())lock_->unlock();
        lock_.reset();key_.fill('\0');key_.clear();
        platform_.finish();
        if(quit)QCoreApplication::quit();
    }
};

// Qt Activity: никогда не открывает профиль/Keystore службы напрямую.
class Panel final:public QWidget {
    QLabel *status_,*message_,*identity_,*address_,*remaining_,*key_,*policyStatus_,*clockStatus_;
    QPushButton *start_,*stop_,*reveal_,*rotate_,*lan_,*configure_,*recover_,*policyInfo_,*sessionMode_,*screenMode_;
    QTimer poll_,hide_;
    bool busy_=false,javaBusy_=false,connected_=false,canPair_=false,canMode_=false,screenSelected_=false,modal_=false;
    QString path_;
    void conceal(){hide_.stop();key_->clear();key_->hide();reveal_->setText("Показать ключ");}
    void buttons(){
        start_->setEnabled(!javaBusy_&&!connected_);
        stop_->setEnabled(!busy_&&connected_);
        reveal_->setEnabled(!busy_&&connected_&&canPair_);
        rotate_->setEnabled(!busy_&&connected_&&canPair_);
        lan_->setEnabled(!javaBusy_);
        configure_->setEnabled(!javaBusy_&&!connected_);
        recover_->setEnabled(!javaBusy_&&!connected_);
        policyInfo_->setEnabled(!javaBusy_&&!connected_);
        sessionMode_->setEnabled(!busy_&&canMode_&&screenSelected_);
        screenMode_->setEnabled(!busy_&&canMode_&&!screenSelected_);
    }
    void applyStatus(const QJsonObject& o){
        const bool ok=o.value("ok").toBool();
        connected_=ok;canPair_=ok&&o.value("keyReady").toBool();
        canMode_=ok&&o.value("canMode").toBool();screenSelected_=ok&&o.value("screenMode").toBool();
        status_->setText(ok?o.value("phase").toString():"Служба не отвечает или остановлена");
        identity_->setText(ok?o.value("id").toString():QString{});
        address_->setText(ok?o.value("ip").toString():QString{});
        remaining_->setText(ok&&o.contains("remaining")?o.value("state").toString()+" · "+
            durationText(o.value("remaining").toInt()):QString{});
        policyStatus_->setText(ok?o.value("policy").toString():"Настройка игр и восстановление доступны после остановки службы.");
        clockStatus_->setText(ok?o.value("clock").toString():"Режим времени доступен после запуска службы.");
        if(!canPair_)conceal();
        if(ok){
            auto msg=o.value("message").toString();
            if(!o.value("storage").toString().isEmpty())msg+=" "+o.value("storage").toString();
            message_->setText(msg.trimmed());
        }
        buttons();
    }
    void request(QByteArray cmd,std::function<void(QJsonObject)> done){
        if(busy_)return;
        if(path_.isEmpty()){
            done(QJsonObject{{"ok",false},{"message","Нет закрытого каталога приложения."}});return;
        }
        busy_=true;buttons();
        auto* socket=new QLocalSocket(this);socket->setReadBufferSize(maxLocalReply+1);
        struct Request {QByteArray data;bool finished=false;};
        auto job=std::make_shared<Request>();
        auto complete=[this,socket,job,done=std::move(done)](QJsonObject o){
            if(job->finished)return;
            job->finished=true;socket->abort();socket->deleteLater();busy_=false;
            done(std::move(o));buttons();
        };
        auto error=[complete]{complete(QJsonObject{{"ok",false},{"message","Служба не отвечает."}});};
        auto receive=[socket,job,complete,error]{
            if(job->finished)return;
            job->data+=socket->readAll();
            if(job->data.size()>qsizetype(maxLocalReply)){error();return;}
            const auto newline=job->data.indexOf('\n');
            if(newline<0)return;
            if(newline!=job->data.size()-1){error();return;}
            const auto doc=QJsonDocument::fromJson(job->data.left(newline));
            if(!doc.isObject()||!doc.object().value("ok").isBool()){error();return;}
            complete(doc.object());
        };
        connect(socket,&QLocalSocket::connected,this,[socket,cmd]{socket->write(cmd);});
        connect(socket,&QLocalSocket::readyRead,this,receive);
        connect(socket,&QLocalSocket::disconnected,this,[receive,error]{receive();error();});
        connect(socket,&QLocalSocket::errorOccurred,this,[receive,error](QLocalSocket::LocalSocketError){receive();error();});
        QTimer::singleShot(1500,socket,error);
        socket->connectToServer(path_);
    }
    void refresh(){
        if(!busy_&&!modal_&&QGuiApplication::applicationState()==Qt::ApplicationActive)request("STATUS\n",[this](QJsonObject o){applyStatus(o);});
    }
    void javaAction(const char* method,const char* target=bridge){
        if(javaBusy_)return;
        javaBusy_=true;buttons();
        auto* watcher=new QFutureWatcher<QVariant>(this);
        connect(watcher,&QFutureWatcher<QVariant>::finished,this,[this,watcher]{
            javaBusy_=false;
            if(watcher->future().resultCount()>0)message_->setText(watcher->future().result().toString());
            else message_->setText("Действие Android не завершено.");
            watcher->deleteLater();buttons();
        });
        watcher->setFuture(QNativeInterface::QAndroidApplication::runOnAndroidMainThread([method,target]{
            return QVariant(contextCall(method,target));
        }));
    }
public:
    Panel(){
        const auto profile=profilePath();
        if(!profile.isEmpty())path_=socketPath(profile);
        setWindowTitle("Родительский контроль — сервер 0.9.2 Beta");
        auto* layout=new QVBoxLayout(this);
        auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);
        layout->addWidget(scroll);
        auto* body=new QWidget;auto* box=new QVBoxLayout(body);scroll->setWidget(body);
        auto label=[box](const QString& content){
            auto* l=new QLabel(content);l->setTextFormat(Qt::PlainText);l->setWordWrap(true);box->addWidget(l);return l;
        };
        auto button=[box](const QString& content){auto* b=new QPushButton(content);box->addWidget(b);return b;};
        label("Телефон ребёнка · напоминания и выбранные игры");
        label("Приложение показывает уведомления. На управляемом устройстве Device Owner можно ограничивать только отдельно выбранные игры. Телефон не блокируется и не выключается.");
        status_=label("Проверка службы…");remaining_=label({});policyStatus_=label({});clockStatus_=label({});
        label("Идентификатор устройства");identity_=label({});identity_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        label("Адрес локальной сети");address_=label({});
        message_=label({});
        start_=button("Запустить службу");stop_=button("Остановить службу");
        label("Режим времени (между сеансами)");
        sessionMode_=button("Время сеанса");
        screenMode_=button("Активный экран");
        lan_=button("Разрешить локальную сеть");
        configure_=button("Выбрать игры (Device Owner)");
        recover_=button("Снять ограничения / очистить выбор");
        policyInfo_=button("Проверить режим управления");
        reveal_=button("Показать ключ");key_=label({});key_->hide();
        // Ключ можно прочитать только на экране; не копируем его в буфер обмена.
        rotate_=button("Заменить ключ сопряжения");box->addStretch(1);
        hide_.setSingleShot(true);hide_.setInterval(30000);
        connect(&hide_,&QTimer::timeout,this,[this]{conceal();});
        connect(qApp,&QGuiApplication::applicationStateChanged,this,[this](Qt::ApplicationState s){
            if(s!=Qt::ApplicationActive){poll_.stop();conceal();}
            else if(!modal_){poll_.start(1000);refresh();}
        });
        connect(start_,&QPushButton::clicked,this,[this]{javaAction("start");});
        connect(lan_,&QPushButton::clicked,this,[this]{javaAction("requestLan");});
        connect(sessionMode_,&QPushButton::clicked,this,[this]{
            request("MODE SESSION\n",[this](QJsonObject o){message_->setText(o.value("message").toString());refresh();});
        });
        connect(screenMode_,&QPushButton::clicked,this,[this]{
            request("MODE SCREEN\n",[this](QJsonObject o){message_->setText(o.value("message").toString());refresh();});
        });
        connect(configure_,&QPushButton::clicked,this,[this]{javaAction("configure",javaPolicy);});
        connect(recover_,&QPushButton::clicked,this,[this]{javaAction("recover",javaPolicy);});
        connect(policyInfo_,&QPushButton::clicked,this,[this]{javaAction("status",javaPolicy);});
        connect(stop_,&QPushButton::clicked,this,[this]{
            conceal();request("STOP\n",[this](QJsonObject o){message_->setText(o.value("message").toString());});
        });
        connect(reveal_,&QPushButton::clicked,this,[this]{
            if(key_->isVisible()){conceal();return;}
            request("PAIR\n",[this](QJsonObject o){
                const auto value=o.value("key").toString();
                if(o.value("ok").toBool()&&wire::hex64(view(value.toLatin1()))
                    &&QGuiApplication::applicationState()==Qt::ApplicationActive){
                    key_->setText(value);key_->show();reveal_->setText("Скрыть ключ");hide_.start();
                }else message_->setText("Ключ недоступен.");
            });
        });
        connect(rotate_,&QPushButton::clicked,this,[this]{
            modal_=true;poll_.stop();
            const auto answer=QMessageBox::question(this,"Смена ключа",
                "Старое сопряжение перестанет действовать. Продолжить?");
            modal_=false;if(QGuiApplication::applicationState()==Qt::ApplicationActive)poll_.start(1000);
            if(answer!=QMessageBox::Yes)return;
            conceal();request("ROTATE\n",[this](QJsonObject o){message_->setText(o.value("message").toString());refresh();});
        });
        connect(&poll_,&QTimer::timeout,this,[this]{
            if(QGuiApplication::applicationState()==Qt::ApplicationActive)refresh();
        });
        if(QGuiApplication::applicationState()==Qt::ApplicationActive)poll_.start(1000);
        buttons();refresh();
    }
};
}
int main(int argc,char** argv){
    bool service=false;for(int i=1;i<argc;++i)if(QByteArray(argv[i])=="-service")service=true;
    if(service){
        QCoreApplication app(argc,argv);
        QCoreApplication::setOrganizationName("QtParentalControl");
        QCoreApplication::setApplicationName("AndroidServer");
        Host host;
        QObject::connect(&app,&QCoreApplication::aboutToQuit,&host,[&host]{host.stop(false);});
        return app.exec();
    }
    QApplication app(argc,argv);
    QCoreApplication::setOrganizationName("QtParentalControl");
    QCoreApplication::setApplicationName("AndroidServer");
    Panel panel;panel.show();return app.exec();
}
