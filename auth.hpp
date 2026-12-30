#pragma once
#include "protocol.hpp"
#include "wire.hpp"

inline std::string_view view(const QByteArray &data) {
    return {data.constData(), static_cast<std::size_t>(data.size())};
}
inline QByteArray bytes(std::string_view data) {
    return QByteArray(data.data(), static_cast<qsizetype>(data.size()));
}
// Идентификатор сервера и оба случайных challenge связывают весь обмен.
inline QByteArray transcript(const QByteArray &id,const QByteArray &clientNonce,const QByteArray &serverNonce){
    return id+' '+clientNonce+' '+serverNonce;
}
inline QByteArray serverTag(const QByteArray &key,const QByteArray &context){
    return mac(key,"qpc5-server "+context);
}
inline QByteArray commandTag(const QByteArray &key,const QByteArray &context,const QByteArray &body){
    return mac(key,"qpc5-command "+context+' '+body);
}
inline QByteArray responseTag(const QByteArray &key,const QByteArray &context,const QByteArray &body){
    return mac(key,"qpc5-response "+context+' '+body+" OK");
}
inline QByteArray hello(const QByteArray& nonce){return "QPC5 HELLO "+nonce+'\n';}
inline QByteArray challenge(const QByteArray& key,const QByteArray& id,const QByteArray& cn,const QByteArray& sn){
    return "QPC5 CHALLENGE "+sn+' '+serverTag(key,transcript(id,cn,sn))+'\n';
}
inline bool validHello(const QByteArray &line,QByteArray &nonce){
    auto n=wire::helloNonce(view(line));
    if(!n)return false;
    nonce=bytes(*n);return true;
}
inline bool validChallenge(const QByteArray &line,const QByteArray &key,const QByteArray &id,const QByteArray &cn,QByteArray &context){
    auto r=wire::parseChallenge(view(line));
    if(!r||!wire::hex64(view(key))||!wire::hex64(view(cn)))return false;
    auto c=transcript(id,cn,bytes(r->nonce));
    if(!equalMac(bytes(r->tag),serverTag(key,c)))return false;
    context=c;return true;
}
inline bool validCommand(const QByteArray &line,const QByteArray &key,const QByteArray &context,bool &lock,int &seconds){
    auto c=wire::parse(view(line));
    if(!c||context.isEmpty()||!wire::hex64(view(key))
        ||!equalMac(bytes(c->tag),commandTag(key,context,bytes(c->body))))return false;
    lock=c->lock;seconds=c->seconds;return true;
}
