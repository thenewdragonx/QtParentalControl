#pragma once
#include <QObject>
#include "session.hpp"
#include <QString>
#include <QStringList>
#include <functional>
#include <utility>

// Реализация системных действий отделена от сетевого кода и таймера.
// Android получит отдельную реализацию; пароль блокировки ОС никогда не обходится.
namespace qpc {
class SystemActions : public QObject, public ActionPort {
public:
    using Report=std::function<void(bool,QString)>;
    explicit SystemActions(Report report):report_(std::move(report)){}
    void requestLock() override;
    void requestPoweroff() override;
private:
    Report report_;
    void command(QString program,QStringList args,QString action);
};
}
