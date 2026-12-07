#include "backend.h"

#include <QClipboard>
#include <QGuiApplication>

#include "daemon.h"

Backend::Backend(const QString &configPath, const QString &sysfsRoot, const QString &socketPath, QObject *parent)
    : QObject(parent), m_configPath(configPath), m_socketPath(socketPath), m_hardware(sysfsRoot) {
    m_config = LedConfigStore::load(m_configPath);
    m_savedConfig = m_config;

    m_previewClock.start();
    m_previewTimer.setInterval(50);
    connect(&m_previewTimer, &QTimer::timeout, this, &Backend::tickPreview);

    m_previewEventExpiry.setSingleShot(true);
    connect(&m_previewEventExpiry, &QTimer::timeout, this, [this] {
        m_previewEventId.clear();
        tickPreview();
        updatePreviewTimer();
    });

    refreshStatus();
    tickPreview();
    updatePreviewTimer();
}

QVariantList Backend::leds() const {
    auto entry = [&](const QString &id, const LedHardwareInfo &info, const LedProfile &prof) {
        int activeEvents = 0;
        for (const QString &ev : LedConfigStore::orderedEventIds()) {
            if (prof.events.value(ev).enabled)
                ++activeEvents;
        }
        QVariantMap map = info.toVariantMap();
        map["id"] = id;
        map["idleAnimation"] = prof.idle.animation;
        map["idleEnabled"] = prof.idle.enabled;
        map["idleColor"] = prof.idle.color;
        map["enabledEventCount"] = activeEvents;
        return QVariant::fromValue(map);
    };
    return {
        entry(QStringLiteral("power"), m_powerInfo, m_config.power),
        entry(QStringLiteral("lid"), m_lidInfo, m_config.lid),
    };
}

QVariantMap Backend::currentLed() const {
    const LedHardwareInfo &info = (m_selectedLed == QLatin1String("lid")) ? m_lidInfo : m_powerInfo;
    QVariantMap map = info.toVariantMap();
    map["id"] = m_selectedLed;
    return map;
}

QVariantMap Backend::idleEffect() const {
    return m_config.profile(m_selectedLed).idle.toVariantMap();
}

QVariantList Backend::eventRules() const {
    QVariantList list;
    const LedProfile &prof = m_config.profile(m_selectedLed);
    for (const QString &id : LedConfigStore::orderedEventIds()) {
        QVariantMap map = prof.events.value(id).toVariantMap();
        map["id"] = id;
        map["transient"] = LedConfigStore::isTransientEvent(id);
        list.append(map);
    }
    return list;
}

QString Backend::udevInstallCommand() const {
    return QStringLiteral(
        "thinkled udev-rules | sudo tee /etc/udev/rules.d/99-thinkled.rules && "
        "sudo udevadm control --reload-rules && sudo udevadm trigger -s leds");
}

void Backend::selectLed(const QString &ledId) {
    const QString normalized = (ledId == QLatin1String("lid")) ? QStringLiteral("lid") : QStringLiteral("power");
    if (m_selectedLed == normalized)
        return;
    m_selectedLed = normalized;
    emit stateChanged();
}

void Backend::applyEffectChange(LedEffect &effect, const QString &key, const QVariant &value) {
    if (key == QLatin1String("enabled")) {
        effect.enabled = value.toBool();
    } else if (key == QLatin1String("animation")) {
        const QString anim = value.toString();
        if (LedConfigStore::validAnimations().contains(anim))
            effect.animation = anim;
    } else if (key == QLatin1String("intensity")) {
        effect.intensity = qBound(0, value.toInt(), 100);
    } else if (key == QLatin1String("color")) {
        const QString c = value.toString().trimmed().toUpper();
        if (c.size() == 7 && c.startsWith('#'))
            effect.color = c;
    } else if (key == QLatin1String("speedMs")) {
        effect.speedMs = qBound(80, value.toInt(), 3000);
    } else if (key == QLatin1String("durationMs")) {
        effect.durationMs = qBound(0, value.toInt(), 30000);
    }
}

void Backend::setIdleProperty(const QString &key, const QVariant &value) {
    LedEffect &eff = m_config.profile(m_selectedLed).idle;
    const LedEffect before = eff;
    applyEffectChange(eff, key, value);
    if (eff == before)
        return;
    emit stateChanged();
    tickPreview();
    updatePreviewTimer();
}

void Backend::setEventProperty(const QString &eventId, const QString &key, const QVariant &value) {
    if (!LedConfigStore::orderedEventIds().contains(eventId))
        return;
    LedEffect &eff = m_config.profile(m_selectedLed).events[eventId];
    const LedEffect before = eff;
    applyEffectChange(eff, key, value);
    if (eff == before)
        return;
    emit stateChanged();
    tickPreview();
    updatePreviewTimer();
}

bool Backend::save() {
    QString err;
    if (!LedConfigStore::save(m_configPath, m_config, &err)) {
        setNotice(QStringLiteral("error"), err);
        return false;
    }
    m_savedConfig = m_config;

    const bool reloaded = ThinkLedDaemon::sendIpcCommand({{"cmd", "reload"}}, nullptr, m_socketPath);
    if (reloaded) {
        m_daemonRunning = true;
        emit statusChanged();
        setNotice(QStringLiteral("saved_daemon"));
    } else {
        // Apply static idle state directly when the user has write access.
        const LedProfile &p = m_config.power;
        const LedProfile &l = m_config.lid;
        if (m_powerInfo.writable)
            m_hardware.applyFrame(p.sysfsName, LedHardware::computeFrame(p.idle, 0), p.idle);
        if (m_lidInfo.writable)
            m_hardware.applyFrame(l.sysfsName, LedHardware::computeFrame(l.idle, 0), l.idle);
        setNotice(QStringLiteral("saved"));
    }
    emit stateChanged();
    return true;
}

void Backend::revert() {
    m_config = m_savedConfig;
    setNotice(QStringLiteral("reverted"));
    emit stateChanged();
    tickPreview();
    updatePreviewTimer();
}

void Backend::resetDefaults() {
    m_config = AppConfig::defaults();
    setNotice(QStringLiteral("reset"));
    emit stateChanged();
    tickPreview();
    updatePreviewTimer();
}

void Backend::testCurrentLed() {
    const LedProfile &prof = m_config.profile(m_selectedLed);
    const LedEffect &eff = prof.idle;
    if (ThinkLedDaemon::sendIpcCommand(
            {{"cmd", "test"}, {"led", m_selectedLed}, {"effect", eff.toJson()}, {"durationMs", 3000}}, nullptr,
            m_socketPath)) {
        setNotice(QStringLiteral("tested"));
        return;
    }

    QString err;
    if (m_hardware.applyFrame(prof.sysfsName, LedHardware::computeFrame(eff, 0), eff, &err)) {
        setNotice(QStringLiteral("tested"));
    } else {
        setNotice(QStringLiteral("permission_error"), err);
    }
}

void Backend::simulateEvent(const QString &eventId) {
    if (!LedConfigStore::orderedEventIds().contains(eventId))
        return;
    m_previewEventId = eventId;
    m_previewClock.restart();
    m_previewEventExpiry.start(3500);
    tickPreview();
    updatePreviewTimer();

    if (ThinkLedDaemon::sendIpcCommand({{"cmd", "trigger"}, {"event", eventId}, {"durationMs", 3500}}, nullptr,
                                       m_socketPath)) {
        setNotice(QStringLiteral("simulated"), eventId);
    } else {
        setNotice(QStringLiteral("simulated_preview_only"), eventId);
    }
}

void Backend::refreshStatus() {
    m_powerInfo = m_hardware.probe(m_config.power.sysfsName);
    m_lidInfo = m_hardware.probe(m_config.lid.sysfsName);
    m_daemonRunning = ThinkLedDaemon::isDaemonRunning(m_socketPath);
    m_needsUdevSetup = (m_powerInfo.exists && !m_powerInfo.writable) || (m_lidInfo.exists && !m_lidInfo.writable);
    emit statusChanged();
    emit stateChanged();
}

void Backend::setWindowActive(bool active) {
    m_windowActive = active;
    updatePreviewTimer();
}

void Backend::copyUdevCommand() {
    if (auto *clipboard = QGuiApplication::clipboard()) {
        clipboard->setText(udevInstallCommand());
        setNotice(QStringLiteral("copied"));
    }
}

void Backend::setNotice(const QString &kind, const QString &detail) {
    m_statusKind = kind;
    m_statusDetail = detail;
    emit noticeChanged();
}

void Backend::updatePreviewTimer() {
    const LedEffect pEff = !m_previewEventId.isEmpty() && m_config.power.events.value(m_previewEventId).enabled
                               ? m_config.power.events.value(m_previewEventId)
                               : m_config.power.idle;
    const LedEffect lEff = !m_previewEventId.isEmpty() && m_config.lid.events.value(m_previewEventId).enabled
                               ? m_config.lid.events.value(m_previewEventId)
                               : m_config.lid.idle;

    const bool needAnim = m_windowActive && (LedHardware::isAnimated(pEff) || LedHardware::isAnimated(lEff));
    if (needAnim) {
        if (!m_previewTimer.isActive())
            m_previewTimer.start();
    } else {
        m_previewTimer.stop();
    }
}

void Backend::tickPreview() {
    const qint64 elapsed = m_previewClock.elapsed();
    const LedEffect pEff = !m_previewEventId.isEmpty() && m_config.power.events.value(m_previewEventId).enabled
                               ? m_config.power.events.value(m_previewEventId)
                               : m_config.power.idle;
    const LedEffect lEff = !m_previewEventId.isEmpty() && m_config.lid.events.value(m_previewEventId).enabled
                               ? m_config.lid.events.value(m_previewEventId)
                               : m_config.lid.idle;

    const double pLevel = LedHardware::computeFrame(pEff, elapsed).level;
    const double lLevel = LedHardware::computeFrame(lEff, elapsed).level;
    if (!qFuzzyCompare(pLevel + 1.0, m_powerPreviewLevel + 1.0)
        || !qFuzzyCompare(lLevel + 1.0, m_lidPreviewLevel + 1.0)) {
        m_powerPreviewLevel = pLevel;
        m_lidPreviewLevel = lLevel;
        emit previewChanged();
    }
}
