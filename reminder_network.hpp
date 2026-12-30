#pragma once
#include "reminder_service.hpp"
#include "discovery.hpp"

namespace qpc {
// No advertisement before foreground/storage/listener readiness. The caller
// signs this metadata with the normal QPC5 device-specific key.
inline std::optional<DeviceInfo> reminderDeviceInfo(const ReminderService& service,ServiceTicket ticket,
                                                   const QString& id,const QString& name,std::int64_t wall){
    if(!service.canAnnounce(ticket)||!validId(id)||wall<1000||wall>maxWallMs)return {};
    const auto snapshot=service.state(wall);
    if(!snapshot||!validSnapshot(*snapshot))return {};
    DeviceInfo info;
    info.id=id;info.name=name.left(100);info.kind="android";
    info.state=snapshot->state;info.remaining=int((snapshot->leftMs+999)/1000);
    info.issued=wall/1000;
    info.capabilities=QStringList{"lock","start","reminder"};
    if(const auto storage=service.writeState())info.capabilities.append(QString::fromLatin1(storageMarker(*storage)));
    if(snapshot->clockMode==ClockMode::ActiveScreen){
        info.capabilities.append("screen-time");
        if(snapshot->state==Timer::Running){
            switch(service.screenStatus()){
            case ScreenStatus::Counting:info.capabilities.append("screen-counting");break;
            case ScreenStatus::Paused:info.capabilities.append("screen-paused");break;
            default:info.capabilities.append("screen-unknown");break;
            }
        }
    }
    return info;
}
}
