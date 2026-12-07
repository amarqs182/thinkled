#include "ledconfig.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

namespace {

int clampInt(int value, int low, int high) {
    return qBound(low, value, high);
}

QString sanitizeAnimation(const QString &value, const QString &fallback) {
    return LedConfigStore::validAnimations().contains(value) ? value : fallback;
}

QString sanitizeColor(const QString &value, const QString &fallback) {
    const QString trimmed = value.trimmed();
    if (trimmed.size() == 7 && trimmed.startsWith('#')) {
        bool ok = false;
        trimmed.mid(1).toUInt(&ok, 16);
        if (ok)
            return trimmed.toUpper();
    }
    return fallback;
}

} // namespace

bool LedEffect::operator==(const LedEffect &other) const {
    return enabled == other.enabled && animation == other.animation && intensity == other.intensity
           && color == other.color && speedMs == other.speedMs && durationMs == other.durationMs;
}

QJsonObject LedEffect::toJson() const {
    QJsonObject obj;
    obj["enabled"] = enabled;
    obj["animation"] = animation;
    obj["intensity"] = intensity;
    obj["color"] = color;
    obj["speedMs"] = speedMs;
    if (durationMs > 0)
        obj["durationMs"] = durationMs;
    return obj;
}

LedEffect LedEffect::fromJson(const QJsonObject &obj, const LedEffect &fallback) {
    LedEffect out = fallback;
    if (obj.contains("enabled") && obj.value("enabled").isBool())
        out.enabled = obj.value("enabled").toBool();
    if (obj.contains("animation") && obj.value("animation").isString())
        out.animation = sanitizeAnimation(obj.value("animation").toString(), fallback.animation);
    if (obj.contains("intensity") && obj.value("intensity").isDouble())
        out.intensity = clampInt(obj.value("intensity").toInt(), 0, 100);
    if (obj.contains("color") && obj.value("color").isString())
        out.color = sanitizeColor(obj.value("color").toString(), fallback.color);
    if (obj.contains("speedMs") && obj.value("speedMs").isDouble())
        out.speedMs = clampInt(obj.value("speedMs").toInt(), 80, 3000);
    if (obj.contains("durationMs") && obj.value("durationMs").isDouble())
        out.durationMs = clampInt(obj.value("durationMs").toInt(), 0, 30000);
    return out;
}

QVariantMap LedEffect::toVariantMap() const {
    return {
        {"enabled", enabled},
        {"animation", animation},
        {"intensity", intensity},
        {"color", color},
        {"speedMs", speedMs},
        {"durationMs", durationMs},
    };
}

bool LedProfile::operator==(const LedProfile &other) const {
    return id == other.id && sysfsName == other.sysfsName && idle == other.idle && events == other.events;
}

QJsonObject LedProfile::toJson() const {
    QJsonObject obj;
    obj["sysfsName"] = sysfsName;
    obj["idle"] = idle.toJson();
    QJsonObject evObj;
    for (const QString &key : LedConfigStore::orderedEventIds()) {
        if (events.contains(key))
            evObj[key] = events.value(key).toJson();
    }
    obj["events"] = evObj;
    return obj;
}

LedProfile LedProfile::fromJson(const QJsonObject &obj, const LedProfile &fallback) {
    LedProfile out = fallback;
    if (obj.contains("sysfsName") && obj.value("sysfsName").isString()) {
        const QString name = obj.value("sysfsName").toString().trimmed();
        if (!name.isEmpty())
            out.sysfsName = name;
    }
    if (obj.contains("idle") && obj.value("idle").isObject())
        out.idle = LedEffect::fromJson(obj.value("idle").toObject(), fallback.idle);
    if (obj.contains("events") && obj.value("events").isObject()) {
        const QJsonObject evObj = obj.value("events").toObject();
        for (const QString &key : LedConfigStore::orderedEventIds()) {
            const LedEffect base = fallback.events.value(key);
            if (evObj.contains(key) && evObj.value(key).isObject())
                out.events[key] = LedEffect::fromJson(evObj.value(key).toObject(), base);
            else
                out.events[key] = base;
        }
    }
    return out;
}

LedProfile &AppConfig::profile(const QString &ledId) {
    return ledId == "lid" ? lid : power;
}

const LedProfile &AppConfig::profile(const QString &ledId) const {
    return ledId == "lid" ? lid : power;
}

QJsonObject AppConfig::toJson() const {
    QJsonObject root;
    root["version"] = 1;
    QJsonObject leds;
    leds["power"] = power.toJson();
    leds["lid"] = lid.toJson();
    root["leds"] = leds;
    return root;
}

AppConfig AppConfig::fromJson(const QJsonObject &obj) {
    const AppConfig base = defaults();
    AppConfig out = base;
    const QJsonObject leds = obj.value("leds").toObject();
    if (leds.contains("power") && leds.value("power").isObject())
        out.power = LedProfile::fromJson(leds.value("power").toObject(), base.power);
    if (leds.contains("lid") && leds.value("lid").isObject())
        out.lid = LedProfile::fromJson(leds.value("lid").toObject(), base.lid);
    return out;
}

AppConfig AppConfig::defaults() {
    AppConfig cfg;

    // Power button / fingerprint reader ring (tpacpi::power).
    // Use solid (steady on) while the capacitive sensor is actively waiting for a
    // finger so LED switching transients do not trigger false touches.
    cfg.power.id = "power";
    cfg.power.sysfsName = "tpacpi::power";
    cfg.power.idle = {true, "solid", 100, "#FFFFFF", 600, 0};
    cfg.power.events = {
        {"fingerprint_needed", {true, "solid", 100, "#00E676", 250, 0}},
        {"fingerprint_enroll", {true, "solid", 100, "#00E676", 500, 0}},
        {"fingerprint_match", {true, "double_flash", 100, "#00E676", 150, 1200}},
        {"fingerprint_fail", {true, "sos", 100, "#FFB300", 120, 1500}},
        {"notification", {false, "double_flash", 100, "#38BDF8", 180, 2000}},
        {"screen_locked", {false, "pulse", 75, "#FFFFFF", 1200, 0}},
        {"battery_low", {false, "heartbeat", 100, "#FFB300", 1000, 0}},
        {"ac_charging", {false, "solid", 100, "#FFFFFF", 600, 0}},
        {"mic_muted", {false, "blink_slow", 80, "#FF4D4D", 900, 0}},
    };

    // ThinkPad lid logo "i" dot (tpacpi::lid_logo_dot).
    cfg.lid.id = "lid";
    cfg.lid.sysfsName = "tpacpi::lid_logo_dot";
    cfg.lid.idle = {true, "solid", 100, "#FF2020", 800, 0};
    cfg.lid.events = {
        {"fingerprint_needed", {true, "blink_fast", 100, "#FF2020", 250, 0}},
        {"fingerprint_enroll", {true, "pulse", 100, "#FF2020", 500, 0}},
        {"fingerprint_match", {true, "double_flash", 100, "#FF2020", 150, 1200}},
        {"fingerprint_fail", {true, "blink_fast", 100, "#FF2020", 120, 1500}},
        {"notification", {true, "double_flash", 100, "#FF2020", 180, 2000}},
        {"screen_locked", {true, "pulse", 80, "#FF2020", 1200, 0}},
        {"battery_low", {true, "heartbeat", 100, "#FF2020", 1000, 0}},
        {"ac_charging", {false, "solid", 100, "#FF2020", 800, 0}},
        {"mic_muted", {false, "blink_slow", 80, "#FF2020", 900, 0}},
    };

    return cfg;
}

namespace LedConfigStore {

QString defaultConfigPath() {
    const QString env = qEnvironmentVariable("THINKLED_CONFIG");
    if (!env.isEmpty())
        return env;
    const QString base = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
    return base + "/thinkled/config.json";
}

QStringList validAnimations() {
    return {"off", "solid", "blink_slow", "blink_fast", "pulse", "heartbeat", "double_flash", "sos"};
}

QStringList orderedEventIds() {
    return {
        "fingerprint_needed",
        "fingerprint_enroll",
        "fingerprint_match",
        "fingerprint_fail",
        "notification",
        "screen_locked",
        "battery_low",
        "ac_charging",
        "mic_muted",
    };
}

bool isTransientEvent(const QString &eventId) {
    return eventId == "fingerprint_match" || eventId == "fingerprint_fail" || eventId == "notification";
}

int defaultEventDurationMs(const QString &eventId) {
    if (eventId == "fingerprint_match")
        return 1200;
    if (eventId == "fingerprint_fail")
        return 1500;
    if (eventId == "notification")
        return 2000;
    return 0;
}

AppConfig load(const QString &path, QString *error) {
    QFile file(path);
    if (!file.exists())
        return AppConfig::defaults();
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = file.errorString();
        return AppConfig::defaults();
    }
    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = parseErr.errorString();
        return AppConfig::defaults();
    }
    return AppConfig::fromJson(doc.object());
}

bool save(const QString &path, const AppConfig &config, QString *error) {
    const QFileInfo info(path);
    if (!QDir().mkpath(info.absolutePath())) {
        if (error)
            *error = QStringLiteral("Failed to create config directory");
        return false;
    }

    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = file.errorString();
        return false;
    }
    const QByteArray payload = QJsonDocument(config.toJson()).toJson(QJsonDocument::Indented);
    if (file.write(payload) != payload.size()) {
        if (error)
            *error = file.errorString();
        return false;
    }
    if (!file.commit()) {
        if (error)
            *error = file.errorString();
        return false;
    }
    return true;
}

} // namespace LedConfigStore
