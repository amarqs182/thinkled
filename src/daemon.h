#pragma once

#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QLocalServer>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QTimer>

#include "ledconfig.h"
#include "ledhardware.h"

class ThinkLedDaemon : public QObject {
    Q_OBJECT

public:
    explicit ThinkLedDaemon(const QString &configPath = LedConfigStore::defaultConfigPath(),
                            const QString &sysfsRoot = QStringLiteral("/sys/class/leds"),
                            const QString &socketPath = LedHardware::socketPath(),
                            QObject *parent = nullptr);
    ~ThinkLedDaemon() override;

    bool start(bool connectSystemBuses = true);
    void reloadConfig();

    // Public for tests and IPC.
    void setEventActive(const QString &eventId, bool active);
    void triggerTransientEvent(const QString &eventId, int durationMs = 0);
    void startLedTest(const QString &ledId, const LedEffect &effect, int durationMs = 3000);
    LedEffect resolveEffect(const QString &ledId) const;
    QSet<QString> activeEvents() const { return m_activeEvents; }

    static bool sendIpcCommand(const QJsonObject &command, QJsonObject *response = nullptr,
                               const QString &socketPath = LedHardware::socketPath(), int timeoutMs = 400);
    static bool isDaemonRunning(const QString &socketPath = LedHardware::socketPath());

public slots:
    void onVerifyFingerSelected(const QString &finger);
    void onVerifyStatus(const QString &result, bool done);
    void onEnrollStatus(const QString &result, bool done);
    void onFprintPropertiesChanged(const QString &interface, const QVariantMap &changed,
                                   const QStringList &invalidated);
    void onUPowerPropertiesChanged(const QString &interface, const QVariantMap &changed,
                                   const QStringList &invalidated);
    void onLoginPropertiesChanged(const QString &interface, const QVariantMap &changed,
                                  const QStringList &invalidated);

private slots:
    void onConfigChanged();
    void onNewIpcConnection();
    void onMicMuteChanged();
    void tickLed(const QString &ledId);

private:
    struct LedRunner {
        QString ledId;
        QTimer timer;
        QElapsedTimer clock;
        int lastBrightness = -1;
        bool hasTest = false;
        LedEffect testEffect;
        QTimer testExpiry;
    };

    void watchConfigFile();
    void setupDbusWatchers();
    void readInitialUPowerState();
    void readMicMuteState();
    void updateAllLeds();
    void updateLed(const QString &ledId);
    void applyEffectNow(LedRunner &runner, const LedEffect &effect);
    QJsonObject handleIpc(const QJsonObject &req);

    QString m_configPath;
    QString m_socketPath;
    LedHardware m_hardware;
    AppConfig m_config;
    QFileSystemWatcher m_configWatcher;
    QFileSystemWatcher m_micWatcher;
    QLocalServer m_server;

    QSet<QString> m_activeEvents;
    QMap<QString, QTimer *> m_eventTimers;
    QTimer m_fpSafetyTimer;
    QTimer m_enrollSafetyTimer;

    LedRunner m_powerRunner;
    LedRunner m_lidRunner;
};
