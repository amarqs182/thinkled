#pragma once

#include <QColor>
#include <QString>
#include <QVariantMap>

#include "ledconfig.h"

struct LedHardwareInfo {
    QString sysfsName;
    QString path;
    bool exists = false;
    bool writable = false;
    int maxBrightness = 255;
    int currentBrightness = 0;
    bool supportsColor = false;
    bool supportsHardwareDimming = false;
    QString hardwareColor = "white";

    QVariantMap toVariantMap() const;
};

struct AnimationFrame {
    bool lit = false;
    double level = 0.0; // 0.0 .. 1.0 for UI preview and hardware scaling
};

class LedHardware {
public:
    explicit LedHardware(const QString &sysfsRoot = QStringLiteral("/sys/class/leds"));

    QString sysfsRoot() const { return m_sysfsRoot; }
    LedHardwareInfo probe(const QString &sysfsName) const;
    bool writeBrightness(const QString &sysfsName, int value, QString *error = nullptr) const;
    bool writeColor(const QString &sysfsName, const QColor &color, int intensity, QString *error = nullptr) const;
    bool applyFrame(const QString &sysfsName, const AnimationFrame &frame, const LedEffect &effect,
                    QString *error = nullptr) const;
    int readBrightness(const QString &sysfsName) const;

    static AnimationFrame computeFrame(const LedEffect &effect, qint64 elapsedMs);
    static bool isAnimated(const LedEffect &effect);
    static QString udevRulesText();
    static QString systemdUnitText(const QString &binaryPath);
    static QString socketPath();

private:
    QString m_sysfsRoot;
};
