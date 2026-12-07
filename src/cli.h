#pragma once

#include <QString>
#include <QStringList>

namespace ThinkLedCli {

bool isCliInvocation(const QStringList &args);
int run(const QStringList &args, const QString &configPath = QString(),
        const QString &sysfsRoot = QStringLiteral("/sys/class/leds"),
        const QString &socketPath = QString());

} // namespace ThinkLedCli
