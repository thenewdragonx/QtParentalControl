#pragma once
#include <QtCore>
#include <QMessageAuthenticationCode>
// HMAC защищает целостность команд, но не шифрует трафик.
inline QByteArray mac(const QByteArray &key,const QByteArray &body){return QMessageAuthenticationCode::hash(body,key,QCryptographicHash::Sha256).toHex();}
inline QByteArray randomKey(){QByteArray b;for(int i=0;i<8;++i)b+=QByteArray::number(QRandomGenerator::system()->generate(),16).rightJustified(8,'0');return b;}
inline bool equalMac(const QByteArray&a,const QByteArray&b){if(a.size()!=b.size())return false;unsigned char d=0;for(qsizetype i=0;i<a.size();++i)d|=static_cast<unsigned char>(a[i]^b[i]);return d==0;}

// Подпись снимка обнаруживает случайные изменения, но не защищает от владельца ключа.
inline QByteArray snapshotMac(const QByteArray &key,int state,qint64 left,qint64 limit){return mac(key,"timer-v2 "+QByteArray::number(state)+" "+QByteArray::number(left)+" "+QByteArray::number(limit));}
