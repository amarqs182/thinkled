#include "ledhardware.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QtMath>

namespace {

bool readIntFile(const QString &path, int *out) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    bool ok = false;
    const int val = QString::fromUtf8(file.readAll()).trimmed().toInt(&ok);
    if (ok && out)
        *out = val;
    return ok;
}

bool writeTextFile(const QString &path, const QByteArray &data, QString *error) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error)
            *error = file.errorString();
        return false;
    }
    if (file.write(data) != data.size()) {
        if (error)
            *error = file.errorString();
        return false;
    }
    return true;
}

} // namespace

QVariantMap LedHardwareInfo::toVariantMap() const {
    return {
        {"sysfsName", sysfsName},
        {"path", path},
        {"exists", exists},
        {"writable", writable},
        {"maxBrightness", maxBrightness},
        {"currentBrightness", currentBrightness},
        {"supportsColor", supportsColor},
        {"supportsHardwareDimming", supportsHardwareDimming},
        {"hardwareColor", hardwareColor},
    };
}

LedHardware::LedHardware(const QString &sysfsRoot) : m_sysfsRoot(sysfsRoot) {}

LedHardwareInfo LedHardware::probe(const QString &sysfsName) const {
    LedHardwareInfo info;
    info.sysfsName = sysfsName;
    info.path = m_sysfsRoot + "/" + sysfsName;

    const QString brightnessPath = info.path + "/brightness";
    const QFileInfo bInfo(brightnessPath);
    info.exists = bInfo.exists();
    if (info.exists) {
        QFile testFile(brightnessPath);
        info.writable = testFile.open(QIODevice::WriteOnly | QIODevice::Append);
        if (info.writable)
            testFile.close();
        readIntFile(info.path + "/max_brightness", &info.maxBrightness);
        if (info.maxBrightness <= 0)
            info.maxBrightness = 1;
        readIntFile(brightnessPath, &info.currentBrightness);
    }

    info.supportsColor = QFileInfo::exists(info.path + "/multi_intensity");
    if (info.supportsColor) {
        info.hardwareColor = QStringLiteral("rgb");
    } else if (sysfsName.contains(QStringLiteral("lid_logo_dot"))) {
        info.hardwareColor = QStringLiteral("red");
    } else {
        info.hardwareColor = QStringLiteral("white");
    }

    // ThinkPad EC LEDs exposed by thinkpad_acpi report max_brightness=255 in
    // sysfs even though the underlying ACPI LED command is binary on/off.
    info.supportsHardwareDimming = !sysfsName.startsWith(QStringLiteral("tpacpi::")) && info.maxBrightness > 1;
    return info;
}

bool LedHardware::writeBrightness(const QString &sysfsName, int value, QString *error) const {
    const LedHardwareInfo info = probe(sysfsName);
    if (!info.exists) {
        if (error)
            *error = QStringLiteral("LED not found: ") + info.path;
        return false;
    }
    const int clamped = qBound(0, value, info.maxBrightness);
    return writeTextFile(info.path + "/brightness", QByteArray::number(clamped) + "\n", error);
}

bool LedHardware::writeColor(const QString &sysfsName, const QColor &color, int intensity, QString *error) const {
    const QString path = m_sysfsRoot + "/" + sysfsName + "/multi_intensity";
    if (!QFileInfo::exists(path))
        return true;
    const double scale = qBound(0, intensity, 100) / 100.0;
    const int r = qRound(color.red() * scale);
    const int g = qRound(color.green() * scale);
    const int b = qRound(color.blue() * scale);
    const QByteArray payload = QStringLiteral("%1 %2 %3\n").arg(r).arg(g).arg(b).toUtf8();
    return writeTextFile(path, payload, error);
}

bool LedHardware::applyFrame(const QString &sysfsName, const AnimationFrame &frame, const LedEffect &effect,
                             QString *error) const {
    const LedHardwareInfo info = probe(sysfsName);
    if (!info.exists) {
        if (error)
            *error = QStringLiteral("LED not found: ") + info.path;
        return false;
    }

    if (info.supportsColor && frame.lit)
        writeColor(sysfsName, QColor(effect.color), qRound(frame.level * 100.0), nullptr);

    int target = 0;
    if (frame.lit && frame.level > 0.0)
        target = qMax(1, qRound(info.maxBrightness * qBound(0.0, frame.level, 1.0)));
    return writeBrightness(sysfsName, target, error);
}

int LedHardware::readBrightness(const QString &sysfsName) const {
    int val = 0;
    readIntFile(m_sysfsRoot + "/" + sysfsName + "/brightness", &val);
    return val;
}

AnimationFrame LedHardware::computeFrame(const LedEffect &effect, qint64 elapsedMs) {
    const double intensity = qBound(0, effect.intensity, 100) / 100.0;
    if (!effect.enabled || effect.animation == "off" || intensity <= 0.0)
        return {false, 0.0};

    if (effect.animation == "solid")
        return {true, intensity};

    const qint64 speed = qMax<qint64>(80, effect.speedMs);
    const qint64 t = qMax<qint64>(0, elapsedMs);

    if (effect.animation == "blink_slow") {
        const qint64 period = speed * 2;
        const double duty = qBound(0.15, 0.20 + 0.65 * intensity, 0.85);
        const bool on = (t % period) < qRound64(period * duty);
        return {on, on ? intensity : 0.0};
    }

    if (effect.animation == "blink_fast") {
        const qint64 period = qMax<qint64>(140, speed);
        const double duty = qBound(0.20, 0.25 + 0.55 * intensity, 0.80);
        const bool on = (t % period) < qRound64(period * duty);
        return {on, on ? intensity : 0.0};
    }

    if (effect.animation == "pulse") {
        // Smooth breathing curve for preview/dimmable LEDs, with duty-cycle
        // threshold so binary ThinkPad EC LEDs also pulse cleanly.
        const qint64 period = qMax<qint64>(400, speed * 2);
        const double phase = static_cast<double>(t % period) / static_cast<double>(period);
        const double wave = 0.5 * (1.0 - qCos(2.0 * M_PI * phase));
        const double threshold = 1.0 - qBound(0.2, intensity * 0.75, 0.85);
        const bool on = wave >= threshold;
        return {on, wave * intensity};
    }

    if (effect.animation == "heartbeat") {
        // Classic lub-dub double beat followed by a rest.
        const qint64 period = qMax<qint64>(700, speed * 2);
        const double p = static_cast<double>(t % period) / static_cast<double>(period);
        const bool on = (p < 0.12) || (p >= 0.20 && p < 0.34);
        return {on, on ? intensity : 0.0};
    }

    if (effect.animation == "double_flash") {
        const qint64 period = qMax<qint64>(400, speed * 3);
        const double p = static_cast<double>(t % period) / static_cast<double>(period);
        const bool on = (p < 0.15) || (p >= 0.28 && p < 0.43);
        return {on, on ? intensity : 0.0};
    }

    if (effect.animation == "sos") {
        // ... --- ... in 28 time units.
        static constexpr bool pattern[] = {
            true, false, true, false, true, false, false,
            true, true, true, false, true, true, true, false, true, true, true, false, false,
            true, false, true, false, true, false, false, false,
        };
        const qint64 unit = qMax<qint64>(70, speed / 2);
        const int idx = static_cast<int>((t / unit) % static_cast<qint64>(sizeof(pattern) / sizeof(pattern[0])));
        const bool on = pattern[idx];
        return {on, on ? intensity : 0.0};
    }

    return {true, intensity};
}

bool LedHardware::isAnimated(const LedEffect &effect) {
    return effect.enabled && effect.animation != "off" && effect.animation != "solid" && effect.intensity > 0;
}

QString LedHardware::udevRulesText() {
    return QStringLiteral(
        "# Allow local desktop users (wheel) to control ThinkPad LEDs without root\n"
        "ACTION==\"add|change\", SUBSYSTEM==\"leds\", KERNEL==\"tpacpi::power|tpacpi::lid_logo_dot\", "
        "RUN+=\"/usr/bin/chgrp wheel /sys%p/brightness /sys%p/trigger\", "
        "RUN+=\"/usr/bin/chmod 0664 /sys%p/brightness /sys%p/trigger\"\n");
}

QString LedHardware::systemdUnitText(const QString &binaryPath) {
    return QStringLiteral(
               "[Unit]\n"
               "Description=ThinkLED hardware LED event & animation daemon\n"
               "After=graphical-session.target\n"
               "\n"
               "[Service]\n"
               "Type=simple\n"
               "ExecStart=%1 daemon\n"
               "Restart=on-failure\n"
               "RestartSec=2\n"
               "\n"
               "[Install]\n"
               "WantedBy=default.target\n")
        .arg(binaryPath);
}

QString LedHardware::socketPath() {
    const QString env = qEnvironmentVariable("THINKLED_SOCKET");
    if (!env.isEmpty())
        return env;
    QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtime.isEmpty())
        runtime = QDir::tempPath();
    return runtime + "/thinkled.sock";
}
