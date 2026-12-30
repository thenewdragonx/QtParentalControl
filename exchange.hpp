#pragma once
#include "auth.hpp"
#include <utility>

// Обмен QPC5 не зависит от Widgets и транспорта. Один обмен — одна команда.
namespace qpc {
struct Action {
    bool lock = false;
    int seconds = 0;
    QByteArray body;
    bool managed=false;
};

class ServerExchange {
    QByteArray id_, key_, context_;
    enum class Stage { Hello, Command, Done } stage_ = Stage::Hello;
public:
    ServerExchange(QByteArray id, QByteArray key) : id_(std::move(id)), key_(std::move(key)) {}
    struct Result {
        bool accepted = false;
        QByteArray reply;
        std::optional<Action> action;
    };
    Result receive(const QByteArray& line, const QByteArray& serverNonce) {
        const auto stage = stage_;
        // Любая ошибка завершает обмен, повтор использовать невозможно.
        stage_ = Stage::Done;
        if (stage == Stage::Hello) {
            QByteArray cn;
            if (!wire::hex64(view(key_)) || !validHello(line, cn)
                || !wire::hex64(view(serverNonce))) return {};
            context_ = transcript(id_, cn, serverNonce);
            stage_ = Stage::Command;
            return {true, challenge(key_, id_, cn, serverNonce), {}};
        }
        if (stage != Stage::Command) return {};
        bool lock = false; int seconds = 0;
        if (!validCommand(line, key_, context_, lock, seconds)) return {};
        auto p = wire::parse(view(line));
        const auto body = bytes(p->body);
        return {true, "QPC5 OK " + responseTag(key_, context_, body) + '\n',
                Action{lock, seconds, body,p->managed}};
    }
};

class ClientExchange {
    QByteArray id_, key_, nonce_, body_, context_;
    enum class Stage { Challenge, Reply, Done } stage_ = Stage::Challenge;
public:
    ClientExchange(QByteArray id, QByteArray key, QByteArray nonce, QByteArray body)
        : id_(std::move(id)), key_(std::move(key)), nonce_(std::move(nonce)), body_(std::move(body)) {}
    struct Result { bool accepted = false; bool completed = false; QByteArray reply; };
    QByteArray first() const {
        if (!wire::hex64(view(key_)) || !wire::hex64(view(nonce_))
            || !wire::parse(view(body_ + ' ' + QByteArray(64,'a') + '\n'))) return {};
        return hello(nonce_);
    }
    Result receive(const QByteArray& line) {
        const auto stage = stage_;
        stage_ = Stage::Done;
        if (stage == Stage::Challenge) {
            if (!validChallenge(line, key_, id_, nonce_, context_)) return {};
            stage_ = Stage::Reply;
            return {true, false, body_ + ' ' + commandTag(key_,context_,body_) + '\n'};
        }
        if (stage != Stage::Reply ||
            !equalMac(line, "QPC5 OK " + responseTag(key_,context_,body_) + '\n')) return {};
        return {true,true,{}};
    }
};
}
