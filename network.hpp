#pragma once
#include "discovery.hpp"
#include "exchange.hpp"
#include <QTcpServer>
#include <QTcpSocket>
#include <QHash>
#include <QPointer>
#include <functional>
#include <memory>
#include <utility>

namespace qpc {
class CommandServer : public QObject {
    QTcpServer listener_;
    QHash<QTcpSocket*,std::shared_ptr<ServerExchange>> peers_;
    QString id_;
    QByteArray key_;
    std::function<bool(const Action&)> onCommand_;
    const bool managedEndpoint_;
    void accept();
    void closePeer(QTcpSocket* s);
    void receive(QTcpSocket* s);
public:
    CommandServer(QString id, QByteArray key, std::function<bool(const Action&)> callback,bool managedEndpoint=false);
    ~CommandServer() override;
    bool listen(const QHostAddress& address=QHostAddress::AnyIPv4, quint16 port=commandPort);
    QString errorString() const { return listener_.errorString(); }
    quint16 port() const { return listener_.serverPort(); }
    void close();
    // Отзыв старого ключа: все незавершённые соединения немедленно отменяются.
    bool replaceKey(const QByteArray& newKey);
};

class CommandClient : public QObject {
    QPointer<QTcpSocket> socket_;
    std::shared_ptr<ClientExchange> exchange_;
    std::function<void(bool,QString)> done_;
    void receive();
    void finish(bool ok,QString message);
public:
    ~CommandClient() override { cancel(); }
    bool busy() const { return !socket_.isNull(); }
    bool send(const QHostAddress& host,quint16 port,const QString& id,
        const QByteArray& key,bool lock,int seconds,std::function<void(bool,QString)> callback,bool managed=false);
    void cancel(); // Без вызова callback.
};
}
