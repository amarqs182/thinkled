#pragma once

#include <QJsonObject>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

struct LedEffect {
    bool enabled = true;
    QString animation = "solid";
    int intensity = 100;
    QString color = "#FFFFFF";
    int speedMs = 600;
    int durationMs = 0;

    bool operator==(const LedEffect &other) const;
    bool operator!=(const LedEffect &other) const { return !(*this == other); }

    QJsonObject toJson() const;
    static LedEffect fromJson(const QJsonObject &obj, const LedEffect &fallback);
    QVariantMap toVariantMap() const;
};

struct LedProfile {
    QString id;        // "power" or "lid"
    QString sysfsName; // "tpacpi::power" or "tpacpi::lid_logo_dot"
    LedEffect idle;
    QMap<QString, LedEffect> events;

    bool operator==(const LedProfile &other) const;
    bool operator!=(const LedProfile &other) const { return !(*this == other); }

    QJsonObject toJson() const;
    static LedProfile fromJson(const QJsonObject &obj, const LedProfile &fallback);
};

struct AppConfig {
    LedProfile power;
    LedProfile lid;

    bool operator==(const AppConfig &other) const { return power == other.power && lid == other.lid; }
    bool operator!=(const AppConfig &other) const { return !(*this == other); }

    LedProfile &profile(const QString &ledId);
    const LedProfile &profile(const QString &ledId) const;

    QJsonObject toJson() const;
    static AppConfig fromJson(const QJsonObject &obj);
    static AppConfig defaults();
};

namespace LedConfigStore {

QString defaultConfigPath();
QStringList validAnimations();
QStringList orderedEventIds();
bool isTransientEvent(const QString &eventId);
int defaultEventDurationMs(const QString &eventId);

AppConfig load(const QString &path, QString *error = nullptr);
bool save(const QString &path, const AppConfig &config, QString *error = nullptr);

} // namespace LedConfigStore
