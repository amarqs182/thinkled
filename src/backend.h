#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include "ledconfig.h"
#include "ledhardware.h"

class Backend : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString selectedLed READ selectedLed WRITE selectLed NOTIFY stateChanged)
    Q_PROPERTY(QVariantList leds READ leds NOTIFY stateChanged)
    Q_PROPERTY(QVariantMap currentLed READ currentLed NOTIFY stateChanged)
    Q_PROPERTY(QVariantMap idleEffect READ idleEffect NOTIFY stateChanged)
    Q_PROPERTY(QVariantList eventRules READ eventRules NOTIFY stateChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY stateChanged)
    Q_PROPERTY(bool daemonRunning READ daemonRunning NOTIFY statusChanged)
    Q_PROPERTY(bool needsUdevSetup READ needsUdevSetup NOTIFY statusChanged)
    Q_PROPERTY(QString udevInstallCommand READ udevInstallCommand CONSTANT)
    Q_PROPERTY(QString statusKind READ statusKind NOTIFY noticeChanged)
    Q_PROPERTY(QString statusDetail READ statusDetail NOTIFY noticeChanged)
    Q_PROPERTY(double powerPreviewLevel READ powerPreviewLevel NOTIFY previewChanged)
    Q_PROPERTY(double lidPreviewLevel READ lidPreviewLevel NOTIFY previewChanged)
    Q_PROPERTY(QString activePreviewEvent READ activePreviewEvent NOTIFY previewChanged)

public:
    explicit Backend(const QString &configPath = LedConfigStore::defaultConfigPath(),
                     const QString &sysfsRoot = QStringLiteral("/sys/class/leds"),
                     const QString &socketPath = LedHardware::socketPath(),
                     QObject *parent = nullptr);

    QString selectedLed() const { return m_selectedLed; }
    QVariantList leds() const;
    QVariantMap currentLed() const;
    QVariantMap idleEffect() const;
    QVariantList eventRules() const;
    bool dirty() const { return m_config != m_savedConfig; }
    bool daemonRunning() const { return m_daemonRunning; }
    bool needsUdevSetup() const { return m_needsUdevSetup; }
    QString udevInstallCommand() const;
    QString statusKind() const { return m_statusKind; }
    QString statusDetail() const { return m_statusDetail; }
    double powerPreviewLevel() const { return m_powerPreviewLevel; }
    double lidPreviewLevel() const { return m_lidPreviewLevel; }
    QString activePreviewEvent() const { return m_previewEventId; }

    Q_INVOKABLE void selectLed(const QString &ledId);
    Q_INVOKABLE void setIdleProperty(const QString &key, const QVariant &value);
    Q_INVOKABLE void setEventProperty(const QString &eventId, const QString &key, const QVariant &value);
    Q_INVOKABLE bool save();
    Q_INVOKABLE void revert();
    Q_INVOKABLE void resetDefaults();
    Q_INVOKABLE void testCurrentLed();
    Q_INVOKABLE void simulateEvent(const QString &eventId);
    Q_INVOKABLE void refreshStatus();
    Q_INVOKABLE void setWindowActive(bool active);
    Q_INVOKABLE void copyUdevCommand();

    const AppConfig &config() const { return m_config; }

signals:
    void stateChanged();
    void statusChanged();
    void noticeChanged();
    void previewChanged();

private slots:
    void tickPreview();

private:
    void applyEffectChange(LedEffect &effect, const QString &key, const QVariant &value);
    void setNotice(const QString &kind, const QString &detail = QString());
    void updatePreviewTimer();

    QString m_configPath;
    QString m_socketPath;
    LedHardware m_hardware;
    AppConfig m_config;
    AppConfig m_savedConfig;
    QString m_selectedLed = QStringLiteral("power");

    LedHardwareInfo m_powerInfo;
    LedHardwareInfo m_lidInfo;
    bool m_daemonRunning = false;
    bool m_needsUdevSetup = false;

    QString m_statusKind;
    QString m_statusDetail;

    QTimer m_previewTimer;
    QElapsedTimer m_previewClock;
    QTimer m_previewEventExpiry;
    QString m_previewEventId;
    double m_powerPreviewLevel = 1.0;
    double m_lidPreviewLevel = 1.0;
    bool m_windowActive = true;
};
