#include "network.hpp"
namespace qpc {
CommandServer::CommandServer(QString id,QByteArray key,std::function<bool(const Action&)> callback,bool managedEndpoint)
    : id_(std::move(id)),key_(std::move(key)),onCommand_(std::move(callback)),managedEndpoint_(managedEndpoint) {
    listener_.setMaxPendingConnections(32);
    connect(&listener_,&QTcpServer::newConnection,this,[this]{accept();});
}
CommandServer::~CommandServer(){close();}
bool CommandServer::listen(const QHostAddress& address,quint16 port) {
    if (!validId(id_) || !wire::hex64(view(key_)) || !onCommand_) return false;
    return listener_.listen(address,port);
}
void CommandServer::closePeer(QTcpSocket* s) {
    peers_.remove(s);
    s->disconnect(this);
    s->abort();
    s->deleteLater();
}
void CommandServer::close() {
    listener_.close();
    const auto sockets=peers_.keys();
    for (auto* s:sockets) closePeer(s);
    while (listener_.hasPendingConnections()) {
        if (auto* s=listener_.nextPendingConnection()) closePeer(s);
    }
}
bool CommandServer::replaceKey(const QByteArray& newKey) {
    if (!wire::hex64(view(newKey))) return false;
    const auto sockets=peers_.keys();
    for(auto* s:sockets) closePeer(s);
    while (listener_.hasPendingConnections()) {
        if (auto* s=listener_.nextPendingConnection()) closePeer(s);
    }
    key_=newKey;return true;
}
void CommandServer::accept() {
    while(listener_.hasPendingConnections()) {
        auto* s=listener_.nextPendingConnection();
        if (!s) continue;
        if (peers_.size()>=32) {closePeer(s);continue;}
        peers_.insert(s,std::make_shared<ServerExchange>(id_.toLatin1(),key_));
        s->setReadBufferSize(4096);
        connect(s,&QTcpSocket::disconnected,this,[this,s]{closePeer(s);});
        connect(s,&QTcpSocket::readyRead,this,[this,s]{receive(s);});
        // Контекст таймера — сокет; при уничтожении вызов отменяется.
        QTimer::singleShot(5000,s,[this,s]{if(peers_.contains(s))closePeer(s);});
        if (s->bytesAvailable()) receive(s);
    }
}
void CommandServer::receive(QTcpSocket* s) {
    const auto exchange=peers_.value(s);
    if (!exchange) return;
    if (!s->canReadLine()) {
        if (s->bytesAvailable()>qint64(wire::maxLine))closePeer(s);
        return;
    }
    const auto line=s->readLine(qint64(wire::maxLine+1));
    if (s->bytesAvailable()!=0) {closePeer(s);return;}
    const auto result=exchange->receive(line,randomKey());
    if (!result.accepted) {closePeer(s);return;}
    if (result.action) {
        if(!wire::scopeAllowed(result.action->managed,managedEndpoint_)){closePeer(s);return;}
        // Синхронный callback ядра; подтверждение только после применения.
        const bool applied=onCommand_(*result.action);
        // callback может отозвать ключ или закрыть сервер.
        if (!peers_.contains(s)) return;
        if(!applied){closePeer(s);return;}
        s->write(result.reply);
        s->disconnectFromHost();
    } else {
        s->write(result.reply);
    }
}

bool CommandClient::send(const QHostAddress& host,quint16 port,const QString& id,const QByteArray& key,
                         bool lock,int seconds,std::function<void(bool,QString)> callback,bool managed) {
    if (busy() || host.isNull() || !port || !validId(id) || !callback
        || !wire::hex64(view(key)) || (!lock && (seconds<1 || seconds>86400))) return false;
    const auto body=lock?QByteArray(managed?"QPC5 GAMELOCK 0":"QPC5 LOCK 0"):
        QByteArray(managed?"QPC5 GAMESTART ":"QPC5 START ")+QByteArray::number(seconds);
    exchange_=std::make_shared<ClientExchange>(id.toLatin1(),key,randomKey(),body);
    if(exchange_->first().isEmpty()){exchange_.reset();return false;}
    done_=std::move(callback);
    auto* s=new QTcpSocket(this);
    socket_=s;s->setReadBufferSize(4096);
    connect(s,&QTcpSocket::connected,this,[this,s]{
        if(socket_!=s)return;
        s->write(exchange_->first());
        if(s->bytesAvailable())receive();
    });
    connect(s,&QTcpSocket::readyRead,this,[this,s]{if(socket_==s)receive();});
    connect(s,&QTcpSocket::errorOccurred,this,[this,s](QAbstractSocket::SocketError error){
        if(socket_!=s)return;
        // RemoteHostClosedError arrives before disconnected. An authenticated
        // final ACK may already be buffered; let disconnected drain it too.
        if(error==QAbstractSocket::RemoteHostClosedError){
            if(s->bytesAvailable())receive();
            return;
        }
        finish(false,"Ошибка TCP: "+s->errorString());
    });
    connect(s,&QTcpSocket::disconnected,this,[this,s]{
        if(socket_!=s)return;
        if(s->bytesAvailable())receive();
        if(socket_==s)finish(false,"Соединение закрыто без подтверждения; проверьте состояние");
    });
    QTimer::singleShot(10000,s,[this,s]{if(socket_==s)finish(false,"Тайм-аут; проверьте состояние устройства");});
    s->connectToHost(host,port);
    return true;
}
void CommandClient::receive() {
    auto* s=socket_.data();
    if (!s || !exchange_) return;
    if (!s->canReadLine()) {
        if (s->bytesAvailable()>qint64(wire::maxLine))finish(false,"Слишком длинный ответ");
        return;
    }
    const auto line=s->readLine(qint64(wire::maxLine+1));
    if(s->bytesAvailable()!=0){finish(false,"Лишние данные");return;}
    const auto result=exchange_->receive(line);
    if(!result.accepted){finish(false,"Ошибка аутентификации");return;}
    if(result.completed){finish(true,"Команда подтверждена");return;}
    s->write(result.reply);
}
void CommandClient::cancel() {
    auto* s=socket_.data();
    socket_.clear();exchange_.reset();done_={};
    if(s){s->disconnect(this);s->abort();s->deleteLater();}
}
void CommandClient::finish(bool ok,QString message) {
    auto callback=std::move(done_);
    cancel();
    if(callback)callback(ok,std::move(message));
}
}
