#include <QtWidgets>
#include <QLockFile>
#include <QStandardPaths>
#include <QDir>
#include <QtNetwork>
#include "async_server_storage.hpp"
#include "network.hpp"
#include "system_actions.hpp"
#include "server_runtime.hpp"

int main(int argc,char**argv){
    QApplication app(argc,argv);
    app.setQuitOnLastWindowClosed(false);
    app.setApplicationName("QtParentalControl");
    app.setOrganizationName("QtParentalControl");
    QCommandLineParser parser;parser.addHelpOption();parser.process(app);
    const auto lockDir=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if(lockDir.isEmpty()||!QDir().mkpath(lockDir)){
        QMessageBox::critical(nullptr,"Настройки","Не удалось создать каталог блокировки профиля.");return 1;
    }
    QLockFile instanceLock(QDir(lockDir).filePath("qpc-server.lock"));
    instanceLock.setStaleLockTime(0);
    if(!instanceLock.tryLock(0)){
        QMessageBox::critical(nullptr,"Настройки","Другой экземпляр приложения использует профиль или каталог недоступен.");return 1;
    }
    qpc::AsyncServerStore store;
    // Сеть не включается до успешного чтения ключа и сохранения миграции.
    QProgressDialog progress("Чтение системного хранилища…",QString(),0,0);
    progress.setCancelButton(nullptr);
    progress.setWindowFlag(Qt::WindowCloseButtonHint,false);
    progress.setMinimumDuration(0);
    qpc::ServerInit initial;
    QEventLoop startup;
    bool done=false;
    if(!store.init([&](qpc::ServerInit r){initial=std::move(r);done=true;startup.quit();}))return 1;
    progress.show();
    if(!done)startup.exec();
    progress.hide();
    if(!initial.ok||!initial.durable){
        store.close();
        QMessageBox::critical(nullptr,"Настройки",initial.error+" "+initial.warning+"\nЗапись профиля не подтверждена. Сервер не запущен.");
        return 1;
    }
    const auto wallNow=[] {return QDateTime::currentMSecsSinceEpoch();};
    auto key=initial.key;
    const auto id=initial.id;
    qpc::ServerRuntime session(qpc::RuntimeMode::Desktop,Timer::Clock::now(),wallNow(),initial.snapshot);
    QString startNotice;
    switch(initial.restored){
        case qpc::RestoreResult::Invalid:
        case qpc::RestoreResult::ClockRollback:startNotice="Некорректный снимок таймера. Требуется подтверждение родителя.";break;
        case qpc::RestoreResult::NewGrace:startNotice="Разрешённое время истекло в отсутствие сервера. Начат минутный перерыв.";break;
        case qpc::RestoreResult::ExpiredDuringAbsence:startNotice="Перерыв истёк в отсутствие сервера. Выключение при запуске пропущено.";break;
        default:break;
    }
    QWidget window;
    window.setWindowTitle("QtParentalControl 0.9.3 Beta — сервер");
    auto layout=new QVBoxLayout(&window);
    auto status=new QLabel;
    auto secret=new QLineEdit(QString::fromLatin1(key));
    secret->setReadOnly(true);secret->setEchoMode(QLineEdit::Password);
    layout->addWidget(new QLabel("Ключ сопряжения (передайте только родителю)"));layout->addWidget(secret);
    auto reveal=new QCheckBox("Показать ключ для сопряжения");layout->addWidget(reveal);
    auto rotate=new QPushButton("Сменить ключ сопряжения");layout->addWidget(rotate);
    QObject::connect(reveal,&QCheckBox::toggled,&app,[secret](bool on){secret->setEchoMode(on?QLineEdit::Normal:QLineEdit::Password);});
    layout->addWidget(status);
    auto notice=new QLabel(startNotice);notice->setWordWrap(true);layout->addWidget(notice);
    auto systemStatus=new QLabel;systemStatus->setWordWrap(true);layout->addWidget(systemStatus);
    auto storageStatus=new QLabel;storageStatus->setWordWrap(true);layout->addWidget(storageStatus);
    const QString protection="Хранилище ключа: "+initial.protection;
    QString storageIssue=initial.warning;
    auto shutdown=new QCheckBox("Разрешить системное выключение");layout->addWidget(shutdown);
    bool allowShutdown=initial.allowShutdown,permissionPending=false,rotating=false,credentialsKnown=true;
    shutdown->setChecked(allowShutdown);
    auto quit=new QPushButton("Завершить сервер");layout->addWidget(quit);
    QObject::connect(quit,&QPushButton::clicked,&app,&QApplication::quit);
    window.show();

    QWidget warning;warning.setWindowTitle("Пора сделать перерыв!");
    auto wl=new QVBoxLayout(&warning);
    auto message=new QLabel;message->setAlignment(Qt::AlignCenter);message->setWordWrap(true);
    message->setStyleSheet("font-size: 32px");wl->addWidget(message);
    auto recovery=new QPushButton("Локальное восстановление (введите ключ)");wl->addWidget(recovery);
    qpc::SystemActions actions([&](bool ok,QString text){
        systemStatus->setText((ok?"":"Ошибка: ")+text);
    });
    auto showStorage=[&]{
        QString state=protection;
        if(session.writeState()==qpc::WriteState::Pending)state+="\nСохранение таймера…";
        if(session.writeState()==qpc::WriteState::Failed)state+="\nОшибка записи таймера. Повтор будет выполнен автоматически. Выключение при сбое не выполняется.";
        if(!storageIssue.isEmpty())state+="\n"+storageIssue;
        storageStatus->setText(state);
    };
    std::function<void()> pump;
    pump=[&]{
        if(rotating)return;
        const auto job=session.takeWrite();
        if(!job)return;
        if(!store.save(job->value,[&,rev=job->revision](qpc::StorageResult r){
            if(!session.completeWrite(rev,r.durable,Timer::Clock::now()))return;
            storageIssue=r.durable?r.warning:QString("Ошибка записи таймера: ")+r.error+" "+r.warning;
            showStorage();pump();
        })){
            session.completeWrite(job->revision,false,Timer::Clock::now());storageIssue="Очередь хранилища недоступна";showStorage();
        }
    };
    auto persist=[&](bool force){
        session.checkpoint(wallNow(),force);pump();
        showStorage();
    };
    auto advance=[&]{
        if(session.advance(Timer::Clock::now(),wallNow()))
            systemStatus->setText("Перерыв истёк во время сна/задержки. Автоматическое выключение пропущено.");
    };
    auto refresh=[&](bool force=false){
        advance();
        const auto& timer=session.timer();
        auto left=timer.remaining(session.now());
        if(session.warning()){notice->setText(QString("До перерыва осталось %1 сек.").arg(left));window.show();}
        else if(notice->text().startsWith("До перерыва")){
            if(timer.state!=Timer::Running||left>600)notice->clear();
            else notice->setText(QString("До перерыва осталось %1 сек.").arg(left));
        }
        persist(force);
        status->setText(QString("Состояние: %1; секунд: %2").arg(int(timer.state)).arg(left));
        if(timer.state==Timer::Locked||timer.state==Timer::Expired){
            if(timer.state==Timer::Expired)message->setText("Пора сделать перерыв!\nВремя истекло. Обратитесь к родителю.");
            else if(allowShutdown&&!rotating&&session.writeState()!=qpc::WriteState::Failed)
                message->setText(QString("Пора сделать перерыв!\nДо окончания перерыва: %1 сек.").arg(left));
            else message->setText("Пора сделать перерыв!\nВыключение отключено.");
            if(!warning.isVisible())warning.showFullScreen();
        }else warning.hide();
        session.dispatchDesktop(allowShutdown&&!rotating&&!permissionPending,actions);
    };
    QObject::connect(shutdown,&QCheckBox::toggled,&app,[&](bool enabled){
        if(rotating||permissionPending||!credentialsKnown)return;
        // Отзыв разрешения действует сразу; выдача — лишь после подтверждения записи.
        allowShutdown=false;permissionPending=true;shutdown->setEnabled(false);rotate->setEnabled(false);
        if(!store.setShutdown(enabled,[&,enabled](qpc::StorageResult r){
            permissionPending=false;allowShutdown=enabled&&r.durable;
            {QSignalBlocker block(shutdown);shutdown->setChecked(allowShutdown);}
            shutdown->setEnabled(!rotating);rotate->setEnabled(!rotating);
            if(!r.durable)storageIssue=r.error;
            refresh();
        })){
            permissionPending=false;
            {QSignalBlocker block(shutdown);shutdown->setChecked(false);}
            shutdown->setEnabled(true);rotate->setEnabled(true);storageIssue="Очередь хранилища недоступна";
        }
        refresh();
    });
    QObject::connect(recovery,&QPushButton::clicked,&app,[&]{
        if(rotating)return;
        bool ok=false;
        auto entered=QInputDialog::getText(&warning,"Восстановление","Ключ",QLineEdit::Password,{},&ok);
        if(ok&&!rotating&&equalMac(entered.toLatin1(),key)){
            advance();session.command(false,int(session.timer().limit.count()));refresh(true);
        }
    });
    qpc::CommandServer network(id,key,[&](const qpc::Action& action){
        advance();
        if(!session.command(action.lock,action.seconds))return false;
        refresh(true);return true;
    });
    bool listening=false;
    auto tryListen=[&]{
        if(rotating||!credentialsKnown||listening)return;
        listening=network.listen();
        if(!listening)systemStatus->setText("Сеть недоступна; локальный таймер продолжает работать. "+network.errorString());
        else systemStatus->setText("Сетевой сервер доступен.");
    };
    tryListen();
    QUdpSocket udp;
    auto announceNow=[&]{
        if(rotating||!listening)return;
        const auto& timer=session.timer();
        qpc::DeviceInfo info;info.id=id;info.name=QHostInfo::localHostName();info.state=int(timer.state);
        info.remaining=int(timer.remaining(session.now()));info.issued=QDateTime::currentSecsSinceEpoch();
        info.capabilities.append(QString::fromLatin1(qpc::storageMarker(session.writeState())));
        qpc::broadcastAnnouncement(udp,info,key);
    };
    QObject::connect(rotate,&QPushButton::clicked,&app,[&]{
        if(rotating||permissionPending||!credentialsKnown)return;
        bool ok=false;
        auto entered=QInputDialog::getText(&window,"Отзыв ключа",
            "Введите текущий ключ. Все ранее сопряжённые клиенты потеряют доступ.",
            QLineEdit::Password,{},&ok);
        if(!ok||rotating||permissionPending)return;
        if(!equalMac(entered.toLatin1(),key)){systemStatus->setText("Неверный ключ");return;}
        const auto newKey=randomKey();
        advance();rotating=true;network.close();listening=false;
        rotate->setEnabled(false);recovery->setEnabled(false);shutdown->setEnabled(false);
        auto finished=[&,newKey](qpc::StorageResult r){
            if(r.ok){
                key=newKey;network.replaceKey(key);
                secret->setText(QString::fromLatin1(key));secret->setEchoMode(QLineEdit::Password);reveal->setChecked(false);
                systemStatus->setText("Ключ изменён. Введите новый ключ на телефоне родителя.");
            }else systemStatus->setText("Ошибка смены ключа. Используется прежний ключ.");
            storageIssue=r.ok?r.warning:r.error;
            if(!r.durable||!r.ok){
                credentialsKnown=false;allowShutdown=false;
                QSignalBlocker block(shutdown);shutdown->setChecked(false);
                systemStatus->setText("Не подтверждена запись ключа. Сеть отключена до перезапуска сервера.");
            }
            rotating=false;rotate->setEnabled(credentialsKnown);recovery->setEnabled(true);shutdown->setEnabled(credentialsKnown);
            tryListen();
            refresh(true);announceNow();
        };
        if(!store.rotate(newKey,session.snapshot(wallNow()),finished)){
            qpc::StorageResult r;r.error="Очередь хранилища недоступна";finished(r);
        }
        refresh();
    });
    QTimer tick;tick.setTimerType(Qt::PreciseTimer);
    QObject::connect(&tick,&QTimer::timeout,&app,[&]{refresh();});tick.start(200);
    QTimer announce;
    QObject::connect(&announce,&QTimer::timeout,&app,announceNow);announce.start(2000);
    QTimer reconnect;
    QObject::connect(&reconnect,&QTimer::timeout,&app,tryListen);reconnect.start(3000);
    refresh(true);announceNow();
    const int exitCode=app.exec();
    tick.stop();announce.stop();reconnect.stop();network.close();
    // Финальный снимок будет записан после уже принятых операций, включая смену ключа.
    const auto finalWrite=store.finish(session.stop(Timer::Clock::now(),wallNow()));
    if(!finalWrite.durable)qWarning().noquote()<<"Ошибка финального сохранения таймера:"<<finalWrite.error<<finalWrite.warning;
    return exitCode;
}
