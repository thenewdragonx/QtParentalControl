#include <QtWidgets>
#include <QLockFile>
#include <QStandardPaths>
#include <QDir>
#include <QNetworkDatagram>
#ifdef Q_OS_ANDROID
#include <QJniObject>
#include <QFutureWatcher>
#endif
#include "network.hpp"
#include "async_storage.hpp"
#include "client_state.hpp"

namespace {
static_assert(qpc::onlineTimeoutMs==qpc::clientOnlineMs);
#ifdef Q_OS_ANDROID
constexpr auto parentLanBridge="org/qtparentalcontrol/client/ParentLanBridge";
bool lanCall(const char* method){
    const auto context=QNativeInterface::QAndroidApplication::context();
    return context.isValid()&&QJniObject::callStaticMethod<jboolean>(
        parentLanBridge,method,"(Landroid/content/Context;)Z",context.object());
}
#endif
struct ClientDevice {
    qpc::ClientDeviceState model;
    QHostAddress address;
};
qpc::DeviceKind kindOf(const QString& kind){
    if(kind=="desktop")return qpc::DeviceKind::Desktop;
    if(kind=="android")return qpc::DeviceKind::Android;
    return qpc::DeviceKind::Unknown;
}
QString kindText(qpc::DeviceKind kind){
    switch(kind){
        case qpc::DeviceKind::Desktop:return "Компьютер";
        case qpc::DeviceKind::Android:return "Android";
        default:return "Тип не определён";
    }
}
qpc::ClientObservation observation(const qpc::DeviceInfo& info){
    using P=qpc::AppPolicyStatus;
    const bool policy=info.capabilities.contains("app-policy");
    const bool waiting=info.capabilities.contains("policy-wait");
    const bool suspended=info.capabilities.contains("apps-suspended");
    const bool fault=info.capabilities.contains("policy-error");
    const int markers=int(waiting)+int(suspended)+int(fault);
    const bool lock=info.capabilities.contains("lock"),start=info.capabilities.contains("start");
    const bool gameLock=info.capabilities.contains("game-lock"),gameStart=info.capabilities.contains("game-start");
    const auto mode=(markers>1||(!policy&&(markers||gameLock||gameStart))||(policy&&(lock||start)))?
        P::Invalid:!policy?P::None:fault?P::Fault:suspended?P::Suspended:waiting?P::Waiting:P::Ready;
    using C=qpc::ClientClockStatus;
    const bool screen=info.capabilities.contains("screen-time");
    const bool counting=info.capabilities.contains("screen-counting");
    const bool paused=info.capabilities.contains("screen-paused");
    const bool unknown=info.capabilities.contains("screen-unknown");
    const int samples=int(counting)+int(paused)+int(unknown);
    const auto clock=(samples>1||(!screen&&samples))?C::Invalid:!screen?C::Session:
        counting?C::Counting:paused?C::Paused:unknown?C::Unknown:C::ScreenIdle;
    const bool saved=info.capabilities.contains("storage-ok");
    const bool saving=info.capabilities.contains("storage-pending");
    const bool error=info.capabilities.contains("storage-error");
    const auto storage=qpc::storageHealth(saved,saving,error);
    return {kindOf(info.kind),info.state,info.remaining,info.issued,
            policy?gameLock:lock,policy?gameStart:start,info.capabilities.contains("reminder"),mode,clock,storage};
}
QString policyText(qpc::AppPolicyStatus state){
    using P=qpc::AppPolicyStatus;
    switch(state){
        case P::Waiting:return "Игры выбраны; ожидается новая команда";
        case P::Ready:return "Политика игр готова; наши ограничения сняты";
        case P::Suspended:return "Выбранные игры ограничены";
        case P::Fault:return "Ошибка политики; снятие не подтверждено";
        default:return {};
    }
}
QString clockText(qpc::ClientClockStatus clock){
    using C=qpc::ClientClockStatus;
    switch(clock){
    case C::ScreenIdle:return "Активный экран";
    case C::Counting:return "Активный экран: отсчёт";
    case C::Paused:return "Активный экран: пауза";
    case C::Unknown:return "Активный экран: нет надёжного наблюдения";
    default:return "Время сеанса";
    }
}
QString durationText(int seconds){
    return QString("%1:%2:%3").arg(seconds/3600,2,10,QChar('0'))
        .arg(seconds/60%60,2,10,QChar('0')).arg(seconds%60,2,10,QChar('0'));
}
QString stateText(int state,bool reminder=false){
    if(reminder){
        if(state==Timer::Running)return "Идёт отсчёт";
        if(state==Timer::Locked)return "Напоминание о перерыве";
        if(state==Timer::Expired)return "Время истекло (напоминание)";
    }
    switch(state){
        case Timer::Idle:return "Сеанс не начат";
        case Timer::Running:return "Разрешено использование";
        case Timer::Locked:return "Перерыв";
        case Timer::Expired:return "Время истекло";
        default:return "Неизвестное состояние";
    }
}
QString deviceName(const qpc::PairingRecord& e){
    const auto name=e.name.simplified();
    return (name.isEmpty()?QString("Устройство"):name)+" · "+e.id.mid(1,8);
}
QLabel* plainLabel(const QString& text={}){
    auto* l=new QLabel(text);l->setTextFormat(Qt::PlainText);l->setWordWrap(true);return l;
}
}
int main(int argc,char **argv){
    QApplication app(argc,argv);
    app.setApplicationName("QtParentalControl");
    app.setOrganizationName("QtParentalControl");
    const auto lockDir=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if(lockDir.isEmpty()||!QDir().mkpath(lockDir)){
        QMessageBox::critical(nullptr,"Настройки","Не удалось создать каталог блокировки профиля.");return 1;
    }
    QLockFile instanceLock(QDir(lockDir).filePath("qpc-client.lock"));
    instanceLock.setStaleLockTime(0);
    if(!instanceLock.tryLock(0)){
        QMessageBox::critical(nullptr,"Настройки","Другой экземпляр приложения использует профиль или каталог недоступен.");return 1;
    }
    qpc::AsyncRoster store;
    qpc::RosterResult roster;
    QHash<QString,ClientDevice> devices;
    QWidget w;
    w.setWindowTitle("Родительский контроль — 0.9.2 Beta");
    auto outer=new QVBoxLayout(&w);outer->setContentsMargins(0,0,0,0);
    auto scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);
    auto content=new QWidget;auto layout=new QVBoxLayout(content);
    layout->setContentsMargins(16,14,16,16);layout->setSpacing(10);
    scroll->setWidget(content);outer->addWidget(scroll);

    auto title=plainLabel("Родительский контроль");
    QFont heading=title->font();heading.setPointSize(qMax(12,heading.pointSize())+4);heading.setBold(true);title->setFont(heading);
    layout->addWidget(title);
    auto networkStatus=plainLabel("Подключение к локальной сети…");layout->addWidget(networkStatus);
    #ifdef Q_OS_ANDROID
    auto allowLan=new QPushButton("Разрешить локальную сеть");
    allowLan->setMinimumHeight(44);allowLan->hide();layout->addWidget(allowLan);
    bool permissionRequest=false;
#endif
    auto list=new QListWidget;
    list->setSelectionMode(QAbstractItemView::SingleSelection);
    list->setWordWrap(true);list->setTextElideMode(Qt::ElideRight);
    list->setMinimumHeight(168);list->setMaximumHeight(260);
    layout->addWidget(plainLabel("Мои устройства"));layout->addWidget(list);
    auto add=new QPushButton("Добавить / обновить ключ");
    auto cancelPair=new QPushButton("Отменить поиск");cancelPair->hide();
    auto remove=new QPushButton("Удалить сопряжение");
    auto retry=new QPushButton("Повторить чтение хранилища");
    layout->addWidget(add);layout->addWidget(cancelPair);layout->addWidget(remove);layout->addWidget(retry);

    auto selectedName=plainLabel();selectedName->setFont(heading);layout->addWidget(selectedName);
    auto deviceStatus=plainLabel();layout->addWidget(deviceStatus);
    auto countdown=plainLabel("—");QFont timeFont=countdown->font();timeFont.setPointSize(qMax(12,timeFont.pointSize())+12);
    timeFont.setBold(true);countdown->setFont(timeFont);layout->addWidget(countdown);
    auto addressLabel=plainLabel();layout->addWidget(addressLabel);

    layout->addWidget(plainLabel("Разрешённое время нового сеанса"));
    auto hours=new QSpinBox;hours->setRange(0,24);hours->setValue(2);hours->setSuffix(" ч");
    auto minutes=new QSpinBox;minutes->setRange(0,59);minutes->setSuffix(" мин");
    auto timeFields=new QHBoxLayout;timeFields->addWidget(hours);timeFields->addWidget(minutes);layout->addLayout(timeFields);
    auto limitStatus=plainLabel();layout->addWidget(limitStatus);
    auto save=new QPushButton("Сохранить время для устройства");layout->addWidget(save);
    auto discard=new QPushButton("Отменить изменение времени");layout->addWidget(discard);
    auto lock=new QPushButton("Заблокировать");
    auto unlock=new QPushButton("Разблокировать / начать отсчёт");
    layout->addWidget(unlock);layout->addWidget(lock);
    auto status=plainLabel("Чтение списка устройств…");layout->addWidget(status);layout->addStretch();
    for(auto* b:{add,cancelPair,remove,retry,save,discard,lock,unlock})b->setMinimumHeight(44);
    hours->setMinimumHeight(44);minutes->setMinimumHeight(44);

    QUdpSocket udp;
    QElapsedTimer clock;clock.start();
    qint64 lastWall=QDateTime::currentMSecsSinceEpoch(),lastMono=clock.elapsed();
    qpc::CommandClient network;
    QByteArray pendingKey;
    qint64 pendingUntil=0,lastBindAttempt=-3000;
    bool paused=false,bound=false,attemptedLoad=false;
    auto selectedId=[&]{
        auto* item=list->currentItem();
        return item?item->data(Qt::UserRole).toString():QString();
    };
    auto nameOf=[&](const QString& id){return deviceName(roster.entries.value(id));};
    auto invalidateDevices=[&]{
        for(auto& d:devices){d.model.invalidate();d.address=QHostAddress();}
    };
    auto lanAllowed=[&]{
#ifdef Q_OS_ANDROID
        const bool allowed=lanCall("allowed");
        allowLan->setVisible(!allowed);
        allowLan->setEnabled(!paused&&!permissionRequest);
        if(!allowed){
            if(network.busy()){network.cancel();status->setText("Доступ к сети потерян: команда могла быть применена. Проверьте состояние.");}
            if(!pendingKey.isEmpty()){pendingKey.clear();status->setText("Поиск отменён: нет доступа к локальной сети.");}
            if(bound||udp.state()!=QAbstractSocket::UnconnectedState){udp.close();invalidateDevices();}
            bound=false;
            networkStatus->setText("Нет разрешения локальной сети. Разрешите доступ в Android; при необходимости откройте настройки приложения.");
        }
        return allowed;
#else
        return true;
#endif
    };
    auto ensureDiscovery=[&](bool force=false){
        if(paused||!lanAllowed())return;
        if(udp.state()==QAbstractSocket::BoundState){bound=true;return;}
        if(bound)invalidateDevices();
        bound=false;
        const auto now=clock.elapsed();
        if(!force&&now-lastBindAttempt<3000)return;
        lastBindAttempt=now;
        udp.close();
        bound=udp.bind(QHostAddress::AnyIPv4,qpc::discoveryPort,QUdpSocket::ShareAddress|QUdpSocket::ReuseAddressHint);
        networkStatus->setText(bound?"Локальная сеть: ожидание объявлений":"Не удалось начать поиск: "+udp.errorString()+". Повтор через 3 сек.");
    };
    auto refresh=[&]{
        const auto now=clock.elapsed();
        int onlineCount=0;
        for(int i=0;i<list->count();++i){
            auto* item=list->item(i);const auto id=item->data(Qt::UserRole).toString();
            auto it=devices.constFind(id);if(it==devices.cend())continue;
            const auto live=it->model.current(now);
            if(live)++onlineCount;
            auto label=nameOf(id)+"\n"+kindText(it->model.kind())+" — "+(live?(live->appPolicy!=qpc::AppPolicyStatus::None?policyText(live->appPolicy):stateText(live->state,live->reminderOnly)):QString("не в сети"));
            if(live&&live->storage==qpc::StorageHealth::Failed)label+=" · ошибка записи";
            if(item->text()!=label)item->setText(label);
        }
        if(paused)networkStatus->setText("Поиск приостановлен");
        else if(bound)networkStatus->setText(QString("В сети: %1 из %2").arg(onlineCount).arg(roster.entries.size()));
        const auto id=selectedId();
        const auto it=devices.constFind(id);
        const bool has=it!=devices.cend()&&roster.entries.contains(id);
        const bool ready=!paused&&!network.busy()&&!store.busy();
        add->setEnabled(ready&&roster.writable&&bound);
        remove->setEnabled(ready&&roster.writable&&has);
        retry->setVisible(!roster.writable);retry->setEnabled(ready);
        cancelPair->setVisible(!pendingKey.isEmpty());
        hours->setEnabled(ready&&has);minutes->setEnabled(ready&&has&&hours->value()!=24);
        save->setEnabled(ready&&has&&roster.writable&&it->model.dirty()&&it->model.draftValid());
        discard->setEnabled(ready&&has&&it->model.dirty());
        lock->setEnabled(ready&&has&&bound&&it->model.commandAllowed(true,now)&&!it->address.isNull());
        unlock->setEnabled(ready&&has&&bound&&it->model.commandAllowed(false,now)&&!it->address.isNull());
        lock->setText("Заблокировать");unlock->setText("Разблокировать / начать отсчёт");
        if(!has){
            selectedName->setText("Выберите устройство");deviceStatus->setText("Нет выбранного сопряжения");
            countdown->setText("—");addressLabel->clear();limitStatus->clear();return;
        }
        selectedName->setText(nameOf(id));
        const auto live=it->model.current(now);
        if(!live){
            deviceStatus->setText(kindText(it->model.kind())+" · не в сети");
            countdown->setText("—");addressLabel->setText("Ожидание подписанного объявления");
        }else{
            const auto left=it->model.remaining(now);
            QString phase=kindText(live->kind)+" · "+stateText(live->state,live->reminderOnly);
            if(live->appPolicy!=qpc::AppPolicyStatus::None){
                lock->setText("Ограничить выбранные игры");
                unlock->setText("Разрешить игры / начать отсчёт");
                phase=kindText(live->kind)+" · "+policyText(live->appPolicy)+" · "+stateText(live->state,true);
                if(live->appPolicy==qpc::AppPolicyStatus::Fault){
                    lock->setEnabled(false);
                    unlock->setText("Попытаться снять ограничения");
                }
            }else if(live->reminderOnly){
                lock->setText("Попросить сделать перерыв");unlock->setText("Начать отсчёт");
                phase+=" · только напоминания, без блокировки ОС";
            }
            phase+=" · "+clockText(live->clock);
            if(live->storage==qpc::StorageHealth::Failed)phase+=" · ошибка сохранения; остаток может не восстановиться после сбоя";
            else if(live->storage==qpc::StorageHealth::Pending)phase+=" · запись не подтверждена";
            else if(live->storage==qpc::StorageHealth::Committed)phase+=" · снимок сохранён";
            if(left&&*left==0)phase+=" · ожидание обновления";
            deviceStatus->setText(phase);
            countdown->setText(left?durationText(*left):QString("—"));
            addressLabel->setText("IP: "+it->address.toString()+
                (!live->canLock||!live->canStart?" · не все команды доступны":QString()));
        }
        if(!it->model.draftValid())limitStatus->setText("Введите время от 1 минуты до 24 часов.");
        else if(it->model.dirty())
            limitStatus->setText("Не сохранено: "+durationText(it->model.draft())+
                ". При запуске будет отправлено это время.");
        else limitStatus->setText("Сохранено для устройства: "+durationText(it->model.saved())+
            ". Активный сеанс изменится только по команде.");
    };
    #ifdef Q_OS_ANDROID
    QObject::connect(allowLan,&QPushButton::clicked,&w,[&]{
        if(paused||permissionRequest)return;
        permissionRequest=true;allowLan->setEnabled(false);
        auto* watcher=new QFutureWatcher<QVariant>(&w);
        QObject::connect(watcher,&QFutureWatcher<QVariant>::finished,&w,[&,watcher]{
            permissionRequest=false;
            if(watcher->future().resultCount()==0||!watcher->future().result().toBool())
                status->setText("Не удалось открыть запрос. Проверьте разрешения в настройках Android.");
            watcher->deleteLater();ensureDiscovery(true);refresh();
        });
        watcher->setFuture(QNativeInterface::QAndroidApplication::runOnAndroidMainThread([]{
            return QVariant(lanCall("request"));
        }));
    });
#endif
    auto showDraft=[&]{
        const auto it=devices.constFind(selectedId());
        const int duration=it==devices.cend()?qpc::defaultClientLimit:it->model.draft();
        const QSignalBlocker bh(hours),bm(minutes);
        hours->setValue(duration/3600);
        minutes->setMaximum(hours->value()==24?0:59);minutes->setValue(duration/60%60);
        refresh();
    };
    auto rebuild=[&](QString select={}){
        if(select.isEmpty())select=selectedId();
        const QSignalBlocker blocker(list);
        list->clear();int row=-1;
        for(const auto& e:roster.entries){
            auto* item=new QListWidgetItem(list);item->setData(Qt::UserRole,e.id);
            item->setSizeHint(QSize(0,58));
            if(e.id==select)row=list->count()-1;
        }
        if(list->count())list->setCurrentRow(row>=0?row:0);
        showDraft();
    };
    auto applyRoster=[&](qpc::RosterResult r,QString select={},bool clearLive=false){
        // При смене ключа сведения, подписанные прежним ключом, более не актуальны.
        for(auto it=devices.begin();it!=devices.end();){
            if(!r.entries.contains(it.key()))it=devices.erase(it);
            else {
                if(clearLive||roster.entries.value(it.key()).key!=r.entries.value(it.key()).key){
                    it->model.invalidate();it->address=QHostAddress();
                }
                ++it;
            }
        }
        roster=std::move(r);
        for(const auto& e:roster.entries)devices[e.id].model.syncSaved(e.limitSeconds,kindOf(e.kind));
        rebuild(select);
    };
    QObject::connect(list,&QListWidget::currentItemChanged,&w,[&](QListWidgetItem*,QListWidgetItem*){showDraft();});
    auto editDraft=[&]{
        const auto id=selectedId();auto it=devices.find(id);
        if(it==devices.end())return;
        const QSignalBlocker block(minutes);
        minutes->setMaximum(hours->value()==24?0:59);
        it->model.edit(hours->value(),minutes->value());refresh();
    };
    QObject::connect(hours,&QSpinBox::valueChanged,&w,[&](int){editDraft();});
    QObject::connect(minutes,&QSpinBox::valueChanged,&w,[&](int){editDraft();});
    QObject::connect(discard,&QPushButton::clicked,&w,[&]{
        auto it=devices.find(selectedId());if(it==devices.end())return;
        it->model.discard();showDraft();
    });
    QObject::connect(save,&QPushButton::clicked,&w,[&]{
        const auto id=selectedId();const auto it=devices.constFind(id);
        if(paused||store.busy()||network.busy()||!roster.writable||it==devices.cend()||!it->model.dirty()||!it->model.draftValid())return;
        const int duration=it->model.draft();const auto name=nameOf(id);
        status->setText("Сохранение времени: "+name);
        if(!store.setLimit(id,duration,[&,name](qpc::RosterResult r){
            const auto message=r.ok?QString("Время сохранено для ")+name+". "+r.warning:"Не удалось сохранить время: "+r.error;
            applyRoster(std::move(r));status->setText(message);refresh();
        }))status->setText("Очередь хранилища недоступна");
        refresh();
    });
    auto load=[&]{
        if(store.busy()||network.busy()||paused)return;
        pendingKey.clear();attemptedLoad=true;status->setText("Чтение системного хранилища…");
        if(!store.load([&](qpc::RosterResult r){
            const auto message=r.ok?(r.warning.isEmpty()?QString("Выберите устройство или добавьте новое"):r.warning)
                :"Ошибка хранилища: "+r.error+". Проверьте профиль и повторите чтение.";
            applyRoster(std::move(r),{},true);status->setText(message);refresh();
        }))status->setText("Очередь хранилища недоступна");
        refresh();
    };
    QObject::connect(retry,&QPushButton::clicked,&w,load);
    QObject::connect(add,&QPushButton::clicked,&w,[&]{
        pendingKey.clear();refresh();
        bool ok=false;
        const auto entered=QInputDialog::getText(&w,"Сопряжение","Введите ключ с экрана своего устройства (64 символа):",
            QLineEdit::Password,{},&ok).trimmed().toLatin1();
        if(!ok||paused||store.busy()||network.busy()||!lanAllowed())return;
        if(!wire::hex64(view(entered))){status->setText("Некорректный ключ (64 строчных hex-символа)");return;}
        pendingKey=entered;pendingUntil=clock.elapsed()+60000;
        status->setText("Ожидание подписанного объявления (60 секунд)…");refresh();
    });
    QObject::connect(cancelPair,&QPushButton::clicked,&w,[&]{
        pendingKey.clear();status->setText("Поиск для сопряжения отменён");refresh();
    });
    QObject::connect(remove,&QPushButton::clicked,&w,[&]{
        const auto id=selectedId();pendingKey.clear();refresh();
        if(id.isEmpty()||QMessageBox::question(&w,"Удалить устройство","Удалить ключ из этого клиента? На сервере ограничения сохранятся.")
            !=QMessageBox::Yes)return;
        if(paused||store.busy()||network.busy()||!roster.entries.contains(id)||!roster.writable)return;
        status->setText("Удаление сопряжения…");
        if(!store.remove(id,[&](qpc::RosterResult r){
            const auto message=r.ok?QString("Устройство удалено. Для отзыва ключа смените его на сервере. ")+r.warning:
                "Не удалось сохранить список: "+r.error;
            applyRoster(std::move(r));status->setText(message);refresh();
        }))status->setText("Очередь хранилища недоступна");
        refresh();
    });

    QTimer drainTimer;drainTimer.setSingleShot(true);
    auto drain=[&]{
        if(paused||!lanAllowed()){refresh();return;}
        // Ограничиваем работу за один проход, чтобы поток UDP не задерживал интерфейс.
        for(int count=0;count<128&&udp.hasPendingDatagrams();++count){
            if(udp.pendingDatagramSize()>qpc::maxDatagram){udp.receiveDatagram(1);continue;}
            const auto datagram=udp.receiveDatagram(qpc::maxDatagram);
            if(datagram.senderAddress().isNull()||datagram.senderAddress().protocol()!=QAbstractSocket::IPv4Protocol)continue;
            const auto msg=qpc::parseAnnouncement(datagram.data(),QDateTime::currentSecsSinceEpoch());
            if(!msg)continue;
            const auto observed=observation(msg->info);
            if(!qpc::validObservation(observed))continue;
            const auto id=msg->info.id;
            if(!store.busy()&&!network.busy()&&!pendingKey.isEmpty()&&clock.elapsed()<=pendingUntil
                    &&qpc::verifyAnnouncement(*msg,pendingKey)){
                const auto candidate=pendingKey;pendingKey.clear();status->setText("Сохранение сопряжения…");
                if(!store.pair(*msg,candidate,[&,id](qpc::RosterResult r){
                    const bool ok=r.ok;const auto message=ok?QString("Сопряжение сохранено. ")+r.warning:
                        "Не удалось сохранить ключ: "+r.error;
                    applyRoster(std::move(r),id);
                    // Адрес после записи берём из следующего свежего объявления.
                    if(ok&&devices.contains(id)){devices[id].model.invalidate();devices[id].address=QHostAddress();}
                    status->setText(message);refresh();
                }))status->setText("Очередь хранилища недоступна");
            }
            const auto record=roster.entries.constFind(id);
            if(record==roster.entries.cend()||!qpc::verifyAnnouncement(*msg,record->key))continue;
            auto d=devices.find(id);
            if(d!=devices.end()&&d->model.observe(observed,clock.elapsed()))d->address=datagram.senderAddress();
        }
        refresh();
        if(udp.hasPendingDatagrams()&&!drainTimer.isActive())drainTimer.start(0);
    };
    QObject::connect(&udp,&QUdpSocket::readyRead,&w,drain);
    QObject::connect(&drainTimer,&QTimer::timeout,&w,drain);
    QTimer expiry;
    QObject::connect(&expiry,&QTimer::timeout,&w,[&]{
        const auto wall=QDateTime::currentMSecsSinceEpoch(),mono=clock.elapsed();
        // При сне или изменении календарных часов не считать прежний IP актуальным.
        const auto drift=(wall-lastWall)-(mono-lastMono);
        if(drift>qpc::clientOnlineMs||drift<-qpc::clientOnlineMs)invalidateDevices();
        lastWall=wall;lastMono=mono;
        if(!pendingKey.isEmpty()&&clock.elapsed()>pendingUntil){
            pendingKey.clear();status->setText("Устройство не найдено. Проверьте Wi-Fi и ключ.");
        }
        ensureDiscovery();refresh();
    });
    expiry.start(1000);

    auto send=[&](bool lockCommand){
        ensureDiscovery();
        const auto id=selectedId();const auto it=devices.constFind(id);
        if(paused||!bound||network.busy()||store.busy()||it==devices.cend()||!roster.entries.contains(id)
                ||it->address.isNull()||!it->model.commandAllowed(lockCommand,clock.elapsed())){
            status->setText("Проверьте доступность устройства, команду и время");return;
        }
        const int duration=it->model.draft();const auto address=it->address;
        const auto name=nameOf(id);const auto key=roster.entries.value(id).key;
        const auto live=it->model.current(clock.elapsed());
        if(!live)return;
        const bool managed=live->appPolicy!=qpc::AppPolicyStatus::None;
        status->setText("Аутентификация: "+name);
        if(!network.send(address,qpc::commandPort,id,key,lockCommand,duration,
            [&,name](bool ok,QString message){
                status->setText(name+": "+message+(ok?". Ожидаем новое объявление о состоянии.":
                    ". Команда могла изменить таймер; проверьте подписанное состояние."));
                refresh();
            },managed))status->setText("Не удалось начать обмен");
        refresh();
    };
    QObject::connect(lock,&QPushButton::clicked,&w,[&]{send(true);});
    QObject::connect(unlock,&QPushButton::clicked,&w,[&]{send(false);});
    QObject::connect(&app,&QGuiApplication::applicationStateChanged,&w,[&](Qt::ApplicationState state){
        // Android может приостановить Activity. При возвращении не используем
        // старые адреса, неподтверждённые команды и введённый для поиска ключ.
        if(state==Qt::ApplicationHidden||state==Qt::ApplicationSuspended){
            if(paused)return;
            paused=true;
            if(!pendingKey.isEmpty())status->setText("Поиск отменён при сворачивании приложения.");
            pendingKey.clear();drainTimer.stop();expiry.stop();
            if(network.busy()){network.cancel();status->setText("Связь прервана: команда могла быть применена. Проверьте состояние.");}
            udp.close();bound=false;invalidateDevices();refresh();
        }else if(state==Qt::ApplicationActive&&paused){
            paused=false;invalidateDevices();expiry.start(1000);ensureDiscovery(true);refresh();
            if(!attemptedLoad)load();
        }
    });
    rebuild();w.show();ensureDiscovery(true);load();
    const int result=app.exec();
    expiry.stop();drainTimer.stop();udp.close();network.cancel();store.close();return result;
}
