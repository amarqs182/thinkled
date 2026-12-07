#include "daemon.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>

ThinkLedDaemon::ThinkLedDaemon(const QString &configPath, const QString &sysfsRoot, const QString &socketPath,
                               QObject *parent)
    : QObject(parent), m_configPath(configPath), m_socketPath(socketPath), m_hardware(sysfsRoot) {
    m_powerRunner.ledId = QStringLiteral("power");
    m_lidRunner.ledId = QStringLiteral("lid");

    m_powerRunner.timer.setInterval(50);
    m_lidRunner.timer.setInterval(50);
    connect(&m_powerRunner.timer, &QTimer::timeout, this, [this] { tickLed(QStringLiteral("power")); });
    connect(&m_lidRunner.timer, &QTimer::timeout, this, [this] { tickLed(QStringLiteral("lid")); });

    m_powerRunner.testExpiry.setSingleShot(true);
    m_lidRunner.testExpiry.setSingleShot(true);
    connect(&m_powerRunner.testExpiry, &QTimer::timeout, this, [this] {
        m_powerRunner.hasTest = false;
        m_powerRunner.lastBrightness = -1;
        updateLed(QStringLiteral("power"));
    });
    connect(&m_lidRunner.testExpiry, &QTimer::timeout, this, [this] {
        m_lidRunner.hasTest = false;
        m_lidRunner.lastBrightness = -1;
        updateLed(QStringLiteral("lid"));
    });

    // Safety timeouts so an aborted PAM/fprintd client never leaves a LED stuck blinking.
    m_fpSafetyTimer.setSingleShot(true);
    m_fpSafetyTimer.setInterval(25000);
    connect(&m_fpSafetyTimer, &QTimer::timeout, this, [this] {
        setEventActive(QStringLiteral("fingerprint_needed"), false);
    });

    m_enrollSafetyTimer.setSingleShot(true);
    m_enrollSafetyTimer.setInterval(30000);
    connect(&m_enrollSafetyTimer, &QTimer::timeout, this, [this] {
        setEventActive(QStringLiteral("fingerprint_enroll"), false);
    });

    connect(&m_configWatcher, &QFileSystemWatcher::fileChanged, this, &ThinkLedDaemon::onConfigChanged);
    connect(&m_configWatcher, &QFileSystemWatcher::directoryChanged, this, &ThinkLedDaemon::onConfigChanged);
    connect(&m_micWatcher, &QFileSystemWatcher::fileChanged, this, &ThinkLedDaemon::onMicMuteChanged);
    connect(&m_server, &QLocalServer::newConnection, this, &ThinkLedDaemon::onNewIpcConnection);
}

ThinkLedDaemon::~ThinkLedDaemon() {
    m_server.close();
    QLocalServer::removeServer(m_socketPath);
}

bool ThinkLedDaemon::start(bool connectSystemBuses) {
    m_config = LedConfigStore::load(m_configPath);
    watchConfigFile();

    QLocalServer::removeServer(m_socketPath);
    m_server.listen(m_socketPath);

    if (connectSystemBuses) {
        setupDbusWatchers();
        readInitialUPowerState();
        readMicMuteState();
    }

    updateAllLeds();
    return true;
}

void ThinkLedDaemon::reloadConfig() {
    m_config = LedConfigStore::load(m_configPath);
    m_powerRunner.lastBrightness = -1;
    m_lidRunner.lastBrightness = -1;
    updateAllLeds();
}

void ThinkLedDaemon::watchConfigFile() {
    if (!m_configWatcher.files().isEmpty())
        m_configWatcher.removePaths(m_configWatcher.files());
    if (!m_configWatcher.directories().isEmpty())
        m_configWatcher.removePaths(m_configWatcher.directories());

    const QFileInfo info(m_configPath);
    if (info.exists())
        m_configWatcher.addPath(m_configPath);
    if (info.absoluteDir().exists())
        m_configWatcher.addPath(info.absolutePath());
}

void ThinkLedDaemon::onConfigChanged() {
    watchConfigFile();
    reloadConfig();
}

void ThinkLedDaemon::setupDbusWatchers() {
    QDBusConnection sysBus = QDBusConnection::systemBus();
    if (sysBus.isConnected()) {
        // fprintd / elan-fprintd device signals.
        sysBus.connect(QStringLiteral("net.reactivated.Fprint"),
                       QStringLiteral("/net/reactivated/Fprint/Device/0"),
                       QStringLiteral("net.reactivated.Fprint.Device"),
                       QStringLiteral("VerifyFingerSelected"),
                       this, SLOT(onVerifyFingerSelected(QString)));
        sysBus.connect(QStringLiteral("net.reactivated.Fprint"),
                       QStringLiteral("/net/reactivated/Fprint/Device/0"),
                       QStringLiteral("net.reactivated.Fprint.Device"),
                       QStringLiteral("VerifyStatus"),
                       this, SLOT(onVerifyStatus(QString, bool)));
        sysBus.connect(QStringLiteral("net.reactivated.Fprint"),
                       QStringLiteral("/net/reactivated/Fprint/Device/0"),
                       QStringLiteral("net.reactivated.Fprint.Device"),
                       QStringLiteral("EnrollStatus"),
                       this, SLOT(onEnrollStatus(QString, bool)));
        sysBus.connect(QStringLiteral("net.reactivated.Fprint"),
                       QStringLiteral("/net/reactivated/Fprint/Device/0"),
                       QStringLiteral("org.freedesktop.DBus.Properties"),
                       QStringLiteral("PropertiesChanged"),
                       this, SLOT(onFprintPropertiesChanged(QString, QVariantMap, QStringList)));

        // UPower battery & AC state changes.
        sysBus.connect(QStringLiteral("org.freedesktop.UPower"),
                       QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice"),
                       QStringLiteral("org.freedesktop.DBus.Properties"),
                       QStringLiteral("PropertiesChanged"),
                       this, SLOT(onUPowerPropertiesChanged(QString, QVariantMap, QStringList)));

        // systemd-logind session lock state changes.
        sysBus.connect(QStringLiteral("org.freedesktop.login1"),
                       QString(),
                       QStringLiteral("org.freedesktop.DBus.Properties"),
                       QStringLiteral("PropertiesChanged"),
                       this, SLOT(onLoginPropertiesChanged(QString, QVariantMap, QStringList)));
    }

    const QString micPath = m_hardware.sysfsRoot() + "/platform::micmute/brightness";
    if (QFileInfo::exists(micPath))
        m_micWatcher.addPath(micPath);
}

void ThinkLedDaemon::readInitialUPowerState() {
    QDBusInterface iface(QStringLiteral("org.freedesktop.UPower"),
                         QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice"),
                         QStringLiteral("org.freedesktop.DBus.Properties"),
                         QDBusConnection::systemBus());
    if (!iface.isValid())
        return;

    const QDBusReply<QVariantMap> reply =
        iface.call(QStringLiteral("GetAll"), QStringLiteral("org.freedesktop.UPower.Device"));
    if (reply.isValid())
        onUPowerPropertiesChanged(QStringLiteral("org.freedesktop.UPower.Device"), reply.value(), {});
}

void ThinkLedDaemon::readMicMuteState() {
    const int val = m_hardware.readBrightness(QStringLiteral("platform::micmute"));
    setEventActive(QStringLiteral("mic_muted"), val > 0);
}

void ThinkLedDaemon::onMicMuteChanged() {
    readMicMuteState();
}

void ThinkLedDaemon::onVerifyFingerSelected(const QString &finger) {
    Q_UNUSED(finger);
    setEventActive(QStringLiteral("fingerprint_needed"), true);
    m_fpSafetyTimer.start();
}

void ThinkLedDaemon::onVerifyStatus(const QString &result, bool done) {
    if (done) {
        m_fpSafetyTimer.stop();
        setEventActive(QStringLiteral("fingerprint_needed"), false);
    }

    if (result == QLatin1String("verify-match")) {
        triggerTransientEvent(QStringLiteral("fingerprint_match"));
    } else if (result == QLatin1String("verify-no-match") && done) {
        triggerTransientEvent(QStringLiteral("fingerprint_fail"));
    } else if (result == QLatin1String("verify-retry-scan")) {
        // Keep fingerprint_needed active without blinking/toggling the power LED
        // mid-scan, which can induce capacitive false touches on integrated sensors.
        m_fpSafetyTimer.start();
    }
}

void ThinkLedDaemon::onEnrollStatus(const QString &result, bool done) {
    if (done) {
        m_enrollSafetyTimer.stop();
        setEventActive(QStringLiteral("fingerprint_enroll"), false);
        if (result == QLatin1String("enroll-completed"))
            triggerTransientEvent(QStringLiteral("fingerprint_match"));
        else
            triggerTransientEvent(QStringLiteral("fingerprint_fail"));
    } else {
        setEventActive(QStringLiteral("fingerprint_enroll"), true);
        m_enrollSafetyTimer.start();
    }
}

void ThinkLedDaemon::onFprintPropertiesChanged(const QString &interface, const QVariantMap &changed,
                                               const QStringList &invalidated) {
    Q_UNUSED(invalidated);
    if (interface != QLatin1String("net.reactivated.Fprint.Device"))
        return;
    if (!changed.contains(QStringLiteral("finger-needed")))
        return;

    const bool needed = changed.value(QStringLiteral("finger-needed")).toBool();
    if (!needed) {
        m_fpSafetyTimer.stop();
        m_enrollSafetyTimer.stop();
        setEventActive(QStringLiteral("fingerprint_needed"), false);
        setEventActive(QStringLiteral("fingerprint_enroll"), false);
    } else if (!m_activeEvents.contains(QStringLiteral("fingerprint_needed"))
               && !m_activeEvents.contains(QStringLiteral("fingerprint_enroll"))) {
        setEventActive(QStringLiteral("fingerprint_needed"), true);
        m_fpSafetyTimer.start();
    }
}

void ThinkLedDaemon::onUPowerPropertiesChanged(const QString &interface, const QVariantMap &changed,
                                               const QStringList &invalidated) {
    Q_UNUSED(invalidated);
    if (interface != QLatin1String("org.freedesktop.UPower.Device"))
        return;

    if (changed.contains(QStringLiteral("State"))) {
        const uint state = changed.value(QStringLiteral("State")).toUInt();
        // UPower state 1 = Charging, 2 = Discharging.
        setEventActive(QStringLiteral("ac_charging"), state == 1);
        if (state == 1)
            setEventActive(QStringLiteral("battery_low"), false);
    }
    if (changed.contains(QStringLiteral("Percentage"))) {
        const double pct = changed.value(QStringLiteral("Percentage")).toDouble();
        const bool charging = m_activeEvents.contains(QStringLiteral("ac_charging"));
        setEventActive(QStringLiteral("battery_low"), !charging && pct > 0.0 && pct < 20.0);
    }
}

void ThinkLedDaemon::onLoginPropertiesChanged(const QString &interface, const QVariantMap &changed,
                                              const QStringList &invalidated) {
    Q_UNUSED(invalidated);
    if (interface != QLatin1String("org.freedesktop.login1.Session"))
        return;
    if (changed.contains(QStringLiteral("LockedHint")))
        setEventActive(QStringLiteral("screen_locked"), changed.value(QStringLiteral("LockedHint")).toBool());
}

void ThinkLedDaemon::setEventActive(const QString &eventId, bool active) {
    const bool had = m_activeEvents.contains(eventId);
    if (had == active)
        return;
    if (active)
        m_activeEvents.insert(eventId);
    else
        m_activeEvents.remove(eventId);
    updateAllLeds();
}

void ThinkLedDaemon::triggerTransientEvent(const QString &eventId, int durationMs) {
    int ms = durationMs;
    if (ms <= 0) {
        const int pDur = m_config.power.events.value(eventId).durationMs;
        const int lDur = m_config.lid.events.value(eventId).durationMs;
        ms = qMax(pDur, lDur);
        if (ms <= 0)
            ms = LedConfigStore::defaultEventDurationMs(eventId);
        if (ms <= 0)
            ms = 2000;
    }

    QTimer *timer = m_eventTimers.value(eventId, nullptr);
    if (!timer) {
        timer = new QTimer(this);
        timer->setSingleShot(true);
        connect(timer, &QTimer::timeout, this, [this, eventId] { setEventActive(eventId, false); });
        m_eventTimers.insert(eventId, timer);
    }
    setEventActive(eventId, true);
    timer->start(ms);
}

void ThinkLedDaemon::startLedTest(const QString &ledId, const LedEffect &effect, int durationMs) {
    LedRunner &runner = (ledId == QLatin1String("lid")) ? m_lidRunner : m_powerRunner;
    runner.hasTest = true;
    runner.testEffect = effect;
    runner.lastBrightness = -1;
    runner.clock.restart();
    runner.testExpiry.start(qBound(300, durationMs, 15000));
    updateLed(runner.ledId);
}

LedEffect ThinkLedDaemon::resolveEffect(const QString &ledId) const {
    const LedRunner &runner = (ledId == QLatin1String("lid")) ? m_lidRunner : m_powerRunner;
    if (runner.hasTest)
        return runner.testEffect;

    const LedProfile &profile = m_config.profile(ledId);
    for (const QString &eventId : LedConfigStore::orderedEventIds()) {
        if (!m_activeEvents.contains(eventId))
            continue;
        const LedEffect eff = profile.events.value(eventId);
        if (eff.enabled)
            return eff;
    }
    return profile.idle;
}

void ThinkLedDaemon::updateAllLeds() {
    updateLed(QStringLiteral("power"));
    updateLed(QStringLiteral("lid"));
}

void ThinkLedDaemon::updateLed(const QString &ledId) {
    LedRunner &runner = (ledId == QLatin1String("lid")) ? m_lidRunner : m_powerRunner;
    const LedEffect eff = resolveEffect(ledId);
    runner.clock.restart();
    applyEffectNow(runner, eff);

    if (LedHardware::isAnimated(eff)) {
        if (!runner.timer.isActive())
            runner.timer.start();
    } else {
        runner.timer.stop();
    }
}

void ThinkLedDaemon::tickLed(const QString &ledId) {
    LedRunner &runner = (ledId == QLatin1String("lid")) ? m_lidRunner : m_powerRunner;
    const LedEffect eff = resolveEffect(ledId);
    applyEffectNow(runner, eff);
}

void ThinkLedDaemon::applyEffectNow(LedRunner &runner, const LedEffect &effect) {
    const QString sysfsName = m_config.profile(runner.ledId).sysfsName;
    const AnimationFrame frame = LedHardware::computeFrame(effect, runner.clock.elapsed());
    const LedHardwareInfo info = m_hardware.probe(sysfsName);
    if (!info.exists || !info.writable)
        return;

    int target = 0;
    if (frame.lit && frame.level > 0.0)
        target = qMax(1, qRound(info.maxBrightness * qBound(0.0, frame.level, 1.0)));

    if (target == runner.lastBrightness && !info.supportsColor)
        return;
    runner.lastBrightness = target;
    m_hardware.applyFrame(sysfsName, frame, effect);
}

void ThinkLedDaemon::onNewIpcConnection() {
    while (QLocalSocket *sock = m_server.nextPendingConnection()) {
        connect(sock, &QLocalSocket::readyRead, this, [this, sock] {
            const QByteArray data = sock->readAll().trimmed();
            const QJsonObject req = QJsonDocument::fromJson(data).object();
            const QJsonObject resp = handleIpc(req);
            sock->write(QJsonDocument(resp).toJson(QJsonDocument::Compact) + "\n");
            sock->flush();
            sock->disconnectFromServer();
        });
        connect(sock, &QLocalSocket::disconnected, sock, &QObject::deleteLater);
    }
}

QJsonObject ThinkLedDaemon::handleIpc(const QJsonObject &req) {
    const QString cmd = req.value(QStringLiteral("cmd")).toString();
    if (cmd == QLatin1String("ping"))
        return {{"ok", true}};

    if (cmd == QLatin1String("reload")) {
        reloadConfig();
        return {{"ok", true}};
    }

    if (cmd == QLatin1String("trigger")) {
        const QString ev = req.value(QStringLiteral("event")).toString();
        const int dur = req.value(QStringLiteral("durationMs")).toInt(3500);
        if (!LedConfigStore::orderedEventIds().contains(ev))
            return {{"ok", false}, {"error", "Unknown event"}};
        triggerTransientEvent(ev, dur);
        return {{"ok", true}};
    }

    if (cmd == QLatin1String("test")) {
        const QString led = req.value(QStringLiteral("led")).toString(QStringLiteral("power"));
        const int dur = req.value(QStringLiteral("durationMs")).toInt(3000);
        const LedEffect base = m_config.profile(led).idle;
        const LedEffect eff = LedEffect::fromJson(req.value(QStringLiteral("effect")).toObject(), base);
        startLedTest(led, eff, dur);
        return {{"ok", true}};
    }

    if (cmd == QLatin1String("status")) {
        QJsonArray evs;
        for (const QString &e : m_activeEvents)
            evs.append(e);
        return {
            {"ok", true},
            {"activeEvents", evs},
            {"powerEffect", resolveEffect(QStringLiteral("power")).toJson()},
            {"lidEffect", resolveEffect(QStringLiteral("lid")).toJson()},
        };
    }

    return {{"ok", false}, {"error", "Unknown command"}};
}

bool ThinkLedDaemon::sendIpcCommand(const QJsonObject &command, QJsonObject *response, const QString &socketPath,
                                    int timeoutMs) {
    QLocalSocket sock;
    sock.connectToServer(socketPath);
    if (!sock.waitForConnected(timeoutMs))
        return false;
    sock.write(QJsonDocument(command).toJson(QJsonDocument::Compact) + "\n");
    if (!sock.waitForBytesWritten(timeoutMs))
        return false;
    if (!sock.waitForReadyRead(timeoutMs))
        return false;
    const QJsonDocument doc = QJsonDocument::fromJson(sock.readAll().trimmed());
    if (response && doc.isObject())
        *response = doc.object();
    return doc.isObject() && doc.object().value(QStringLiteral("ok")).toBool();
}

bool ThinkLedDaemon::isDaemonRunning(const QString &socketPath) {
    return sendIpcCommand({{"cmd", "ping"}}, nullptr, socketPath, 200);
}
