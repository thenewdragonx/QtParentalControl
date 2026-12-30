#include "discovery.hpp"
#include <QNetworkInterface>
#include <cmath>

namespace qpc {
QByteArray makeAnnouncement(const DeviceInfo& info, const QByteArray& key) {
    if (!validId(info.id) || !wire::hex64(view(key))) return {};
    QJsonObject o{{"issued",double(info.issued)},{"protocol","QtParentalControl"},{"wire",5},
        {"id",info.id},{"name",info.name.left(100)},{"port",commandPort},{"state",info.state},
        {"remaining",info.remaining},{"kind",info.kind},{"capabilities",QJsonArray::fromStringList(info.capabilities)}};
    const auto payload = QJsonDocument(o).toJson(QJsonDocument::Compact);
    return QJsonDocument(QJsonObject{{"payload",QString::fromLatin1(payload.toBase64())},
        {"mac",QString::fromLatin1(mac(key,"qpc5-discovery "+payload))}}).toJson(QJsonDocument::Compact);
}
std::optional<Announcement> parseAnnouncement(const QByteArray& data, qint64 now) {
    if (data.isEmpty() || data.size() > maxDatagram) return {};
    const auto envelope = QJsonDocument::fromJson(data).object();
    const auto tag = envelope.value("mac").toString().toLatin1();
    if (!wire::hex64(view(tag))) return {};
    const auto payload = QByteArray::fromBase64(envelope.value("payload").toString().toLatin1(),
        QByteArray::AbortOnBase64DecodingErrors);
    const auto o = QJsonDocument::fromJson(payload).object();
    const double issued = o.value("issued").toDouble(-1);
    if (!std::isfinite(issued) || std::floor(issued)!=issued || issued<double(now)-10 || issued>double(now)+10) return {};
    if (o.value("protocol").toString()!="QtParentalControl" || o.value("wire").toInt()!=5
        || o.value("port").toInt()!=commandPort) return {};
    DeviceInfo info;
    info.id=o.value("id").toString();
    if (!validId(info.id)) return {};
    info.name=o.value("name").toString().left(100);
    info.issued=static_cast<qint64>(issued);
    info.state=o.value("state").toInt(-1);
    info.remaining=o.value("remaining").toInt(-1);
    if (info.state<0 || info.state>3 || info.remaining<0 || info.remaining>86400) return {};
    // Расширение обратно совместимо с QPC5 версии 0.4.1.
    info.kind=o.value("kind").toString("desktop");
    if (info.kind!="desktop" && info.kind!="android") return {};
    if (o.contains("capabilities")) {
        if (!o.value("capabilities").isArray()) return {};
        info.capabilities.clear();
        const auto array=o.value("capabilities").toArray();
        if (array.size()>16) return {};
        for (const auto& v:array) {
            if (!v.isString() || v.toString().isEmpty() || v.toString().size()>32) return {};
            if (!info.capabilities.contains(v.toString())) info.capabilities.append(v.toString());
        }
    }
    return Announcement{info,payload,tag};
}
bool verifyAnnouncement(const Announcement& msg,const QByteArray& key) {
    return wire::hex64(view(key)) && equalMac(msg.tag,mac(key,"qpc5-discovery "+msg.payload));
}
void broadcastAnnouncement(QUdpSocket& socket,const DeviceInfo& info,const QByteArray& key) {
    const auto bytes=makeAnnouncement(info,key);
    if (bytes.isEmpty() || bytes.size()>maxDatagram) return;
    socket.writeDatagram(bytes,QHostAddress::Broadcast,discoveryPort);
    for (const auto& iface:QNetworkInterface::allInterfaces())
        if (iface.flags().testFlag(QNetworkInterface::IsUp))
            for (const auto& entry:iface.addressEntries())
                if (!entry.broadcast().isNull()) socket.writeDatagram(bytes,entry.broadcast(),discoveryPort);
}
}
