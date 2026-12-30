#pragma once
#include "auth.hpp"
#include <QHostAddress>
#include <QUdpSocket>

namespace qpc {
inline constexpr quint16 discoveryPort = 45454;
inline constexpr quint16 commandPort = 45455;
inline constexpr qsizetype maxDatagram = 4096;
inline constexpr qint64 onlineTimeoutMs = 12000;
inline constexpr int maxDevices = 64;

struct DeviceInfo {
    QString id, name, kind = "desktop";
    int state = 0, remaining = 0;
    qint64 issued = 0;
    QStringList capabilities{"lock","start"};
};
struct Announcement {
    DeviceInfo info;
    QByteArray payload, tag;
};
inline bool validId(const QString& id) {
    return id.size() == 38 && !QUuid(id).isNull() && QUuid(id).toString() == id;
}
QByteArray makeAnnouncement(const DeviceInfo& info, const QByteArray& key);
std::optional<Announcement> parseAnnouncement(const QByteArray& data, qint64 now);
bool verifyAnnouncement(const Announcement& msg, const QByteArray& key);
void broadcastAnnouncement(QUdpSocket& socket, const DeviceInfo& info, const QByteArray& key);
}
