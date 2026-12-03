#include <QtWidgets>
#include <QtNetwork>
#include "timer.hpp"
#include "protocol.hpp"
#ifdef Q_OS_WIN
#include <windows.h>
#endif
int main(int argc,char**argv){QApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);QSettings settings("QtParentalControl","Server");auto id=settings.value("id",QUuid::createUuid().toString()).toString();settings.setValue("id",id);auto key=settings.value("pairingKey").toByteArray(); if(key.size()!=64){key=randomKey();settings.setValue("pairingKey",key);settings.sync();} // Постоянный ключ сопряжения.
 QWidget window;window.setWindowTitle("QtParentalControl — сервер");auto layout=new QVBoxLayout(&window);auto status=new QLabel;auto secret=new QLineEdit(QString::fromLatin1(key));secret->setReadOnly(true);layout->addWidget(new QLabel("Ключ сопряжения (передайте только родителю)"));layout->addWidget(secret);layout->addWidget(status);auto shutdown=new QCheckBox("Разрешить системное выключение");layout->addWidget(shutdown);auto quit=new QPushButton("Завершить сервер");layout->addWidget(quit);QObject::connect(quit,&QPushButton::clicked,&app,&QApplication::quit);window.show();
 QWidget warning;warning.setWindowTitle("Пора сделать перерыв!");auto wl=new QVBoxLayout(&warning);auto message=new QLabel;message->setAlignment(Qt::AlignCenter);message->setStyleSheet("font-size: 32px");wl->addWidget(message);auto recovery=new QPushButton("Локальное восстановление (введите ключ)");wl->addWidget(recovery);
 Timer timer;QUdpSocket udp;QTcpServer tcp;QHash<QTcpSocket*,QByteArray> challenges;
 auto refresh=[&]{auto now=Timer::Clock::now();auto previous=timer.state;timer.tick(now);auto left=timer.remaining(now);status->setText(QString("Состояние: %1; секунд: %2").arg(int(timer.state)).arg(left));if(timer.state==Timer::Locked){message->setText(QString("Пора сделать перерыв!\nДо выключения: %1 сек.").arg(left));if(!warning.isVisible())warning.showFullScreen();}else warning.hide();if(previous!=Timer::Expired&&timer.state==Timer::Expired&&shutdown->isChecked()){
#ifdef Q_OS_WIN
 QProcess::startDetached("shutdown.exe",{"/s","/t","0"});
#elif defined(Q_OS_MACOS)
 QProcess::startDetached("/sbin/shutdown",{"-h","now"});
#else
 QProcess::startDetached("systemctl",{"poweroff"});
#endif
 }};
 QObject::connect(recovery,&QPushButton::clicked,&app,[&]{bool ok=false;auto entered=QInputDialog::getText(&warning,"Восстановление","Ключ",QLineEdit::Password,{},&ok);if(ok&&equalMac(entered.toLatin1(),key)){timer.start(Timer::Clock::now(),timer.limit);refresh();}});
 if(!tcp.listen(QHostAddress::AnyIPv4,45455)){QMessageBox::critical(&window,"Ошибка",tcp.errorString());return 1;}
 QObject::connect(&tcp,&QTcpServer::newConnection,&app,[&]{while(tcp.hasPendingConnections()){auto s=tcp.nextPendingConnection();if(challenges.size()>=32){s->abort();s->deleteLater();continue;}auto nonce=randomKey();challenges.insert(s,nonce);s->setReadBufferSize(4096);s->write(nonce+'\n');QTimer::singleShot(5000,s,[s]{s->abort();});QObject::connect(s,&QTcpSocket::disconnected,&app,[&,s]{challenges.remove(s);s->deleteLater();});QObject::connect(s,&QTcpSocket::readyRead,&app,[&,s]{if(!s->canReadLine()){if(s->bytesAvailable()>=4096)s->abort();return;}auto line=s->readLine(4096).trimmed();auto parts=line.split(' ');auto challenge=challenges.take(s);if(parts.size()!=3||challenge.isEmpty()||!equalMac(parts[2],mac(key,challenge+' '+parts[0]+' '+parts[1]))){s->disconnectFromHost();return;}bool ok=false;auto seconds=parts[1].toLongLong(&ok);if(!ok||seconds<1||seconds>86400){s->disconnectFromHost();return;}if(parts[0]=="LOCK")timer.lock(Timer::Clock::now());else if(parts[0]=="START")timer.start(Timer::Clock::now(),Timer::Seconds(seconds));else{s->disconnectFromHost();return;}refresh();s->write("OK "+mac(key,"response "+challenge+" "+parts[0]+" "+parts[1])+'\n');s->disconnectFromHost();});}});
 QTimer tick;QObject::connect(&tick,&QTimer::timeout,&app,refresh);tick.start(200);QTimer announce;QObject::connect(&announce,&QTimer::timeout,&app,[&]{QJsonObject o{{"protocol","QtParentalControl"},{"id",id},{"name",QHostInfo::localHostName()},{"port",45455},{"state",int(timer.state)},{"remaining",double(timer.remaining(Timer::Clock::now()))}};auto payload=QJsonDocument(o).toJson(QJsonDocument::Compact); QJsonObject envelope{{"payload",QString::fromLatin1(payload.toBase64())},{"mac",QString::fromLatin1(mac(key,"discovery "+payload))}};auto bytes=QJsonDocument(envelope).toJson(QJsonDocument::Compact);udp.writeDatagram(bytes,QHostAddress::Broadcast,45454);for(auto iface:QNetworkInterface::allInterfaces())if(iface.flags().testFlag(QNetworkInterface::IsUp))for(auto entry:iface.addressEntries())if(!entry.broadcast().isNull())udp.writeDatagram(bytes,entry.broadcast(),45454);});announce.start(2000);refresh();return app.exec();}
