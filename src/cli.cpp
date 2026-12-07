#include "cli.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>

#include "daemon.h"
#include "ledconfig.h"
#include "ledhardware.h"

namespace {

void printUsage(QTextStream &out) {
    out << "Usage: thinkled [command] [options]\n\n"
        << "Commands:\n"
        << "  open                       Launch the desktop GUI (default)\n"
        << "  daemon                     Run the background LED event & animation daemon\n"
        << "  status [--json]            Show hardware LEDs, permissions, and daemon state\n"
        << "  set <power|lid> [opts]     Configure default (idle) LED effect\n"
        << "  event <power|lid> <id> [opts]  Configure an event rule\n"
        << "  test <power|lid> [opts]    Preview an effect on hardware\n"
        << "  trigger <event> [--duration <ms>]  Simulate an event via the daemon\n"
        << "  udev-rules                 Print udev rules for non-root LED access\n"
        << "  systemd-unit               Print systemd --user unit for the daemon\n\n"
        << "Effect options:\n"
        << "  --enable | --disable\n"
        << "  --animation <off|solid|blink_slow|blink_fast|pulse|heartbeat|double_flash|sos>\n"
        << "  --intensity <0-100>\n"
        << "  --color <#RRGGBB>\n"
        << "  --speed <80-3000>\n"
        << "  --duration <ms>\n"
        << "  --json\n";
}

bool parseEffectFlags(const QStringList &args, int startIdx, LedEffect &eff, QString *error) {
    for (int i = startIdx; i < args.size(); ++i) {
        const QString &flag = args[i];
        if (flag == QLatin1String("--json"))
            continue;
        if (flag == QLatin1String("--enable")) {
            eff.enabled = true;
        } else if (flag == QLatin1String("--disable")) {
            eff.enabled = false;
        } else if (flag == QLatin1String("--animation") && i + 1 < args.size()) {
            const QString val = args[++i];
            if (!LedConfigStore::validAnimations().contains(val)) {
                if (error)
                    *error = QStringLiteral("Invalid animation: ") + val;
                return false;
            }
            eff.animation = val;
        } else if (flag == QLatin1String("--intensity") && i + 1 < args.size()) {
            bool ok = false;
            const int v = args[++i].toInt(&ok);
            if (!ok || v < 0 || v > 100) {
                if (error)
                    *error = QStringLiteral("Intensity must be 0..100");
                return false;
            }
            eff.intensity = v;
        } else if (flag == QLatin1String("--color") && i + 1 < args.size()) {
            const QString c = args[++i].trimmed().toUpper();
            bool ok = false;
            if (c.size() != 7 || !c.startsWith('#') || (c.mid(1).toUInt(&ok, 16), !ok)) {
                if (error)
                    *error = QStringLiteral("Color must be #RRGGBB");
                return false;
            }
            eff.color = c;
        } else if (flag == QLatin1String("--speed") && i + 1 < args.size()) {
            bool ok = false;
            const int v = args[++i].toInt(&ok);
            if (!ok || v < 80 || v > 3000) {
                if (error)
                    *error = QStringLiteral("Speed must be 80..3000 ms");
                return false;
            }
            eff.speedMs = v;
        } else if (flag == QLatin1String("--duration") && i + 1 < args.size()) {
            bool ok = false;
            const int v = args[++i].toInt(&ok);
            if (!ok || v < 0 || v > 30000) {
                if (error)
                    *error = QStringLiteral("Duration must be 0..30000 ms");
                return false;
            }
            eff.durationMs = v;
        } else {
            if (error)
                *error = QStringLiteral("Unknown or incomplete option: ") + flag;
            return false;
        }
    }
    return true;
}

} // namespace

namespace ThinkLedCli {

bool isCliInvocation(const QStringList &args) {
    if (args.size() <= 1)
        return false;
    const QString cmd = args[1];
    return cmd != QLatin1String("open");
}

int run(const QStringList &args, const QString &configPathOverride, const QString &sysfsRoot,
        const QString &socketPathOverride) {
    QTextStream out(stdout);
    QTextStream err(stderr);

    const QString configPath = configPathOverride.isEmpty() ? LedConfigStore::defaultConfigPath() : configPathOverride;
    const QString socketPath = socketPathOverride.isEmpty() ? LedHardware::socketPath() : socketPathOverride;
    const bool json = args.contains(QStringLiteral("--json"));
    const QString cmd = args.size() > 1 ? args[1] : QString();

    if (cmd == QLatin1String("-h") || cmd == QLatin1String("--help") || cmd == QLatin1String("help")) {
        printUsage(out);
        return 0;
    }
    if (cmd == QLatin1String("-v") || cmd == QLatin1String("--version")) {
        out << "thinkled " << QCoreApplication::applicationVersion() << "\n";
        return 0;
    }

    if (cmd == QLatin1String("udev-rules")) {
        out << LedHardware::udevRulesText();
        return 0;
    }

    if (cmd == QLatin1String("systemd-unit")) {
        out << LedHardware::systemdUnitText(QCoreApplication::applicationFilePath());
        return 0;
    }

    if (cmd == QLatin1String("daemon")) {
        ThinkLedDaemon daemon(configPath, sysfsRoot, socketPath);
        if (!daemon.start(true)) {
            err << "Failed to start thinkled daemon\n";
            return 1;
        }
        return QCoreApplication::exec();
    }

    LedHardware hw(sysfsRoot);
    AppConfig cfg = LedConfigStore::load(configPath);

    if (cmd == QLatin1String("status")) {
        const LedHardwareInfo powerInfo = hw.probe(cfg.power.sysfsName);
        const LedHardwareInfo lidInfo = hw.probe(cfg.lid.sysfsName);
        const bool running = ThinkLedDaemon::isDaemonRunning(socketPath);

        if (json) {
            QJsonObject root;
            root["configPath"] = configPath;
            root["daemonRunning"] = running;
            root["power"] = QJsonObject::fromVariantMap(powerInfo.toVariantMap());
            root["lid"] = QJsonObject::fromVariantMap(lidInfo.toVariantMap());
            root["config"] = cfg.toJson();
            out << QJsonDocument(root).toJson(QJsonDocument::Indented);
            return 0;
        }

        out << "Daemon: " << (running ? "running" : "stopped") << "\n";
        out << "Config: " << configPath << "\n";
        auto printLed = [&](const char *label, const LedHardwareInfo &info, const LedProfile &prof) {
            out << "  " << label << " (" << info.sysfsName << "): "
                << (info.exists ? "detected" : "missing") << ", "
                << (info.writable ? "writable" : "read-only (install udev rules)") << ", "
                << "color=" << info.hardwareColor << ", "
                << "idle=" << prof.idle.animation << " (" << prof.idle.intensity << "%)\n";
        };
        printLed("power", powerInfo, cfg.power);
        printLed("lid", lidInfo, cfg.lid);
        return 0;
    }

    if (cmd == QLatin1String("set")) {
        if (args.size() < 3 || (args[2] != QLatin1String("power") && args[2] != QLatin1String("lid"))) {
            err << "Usage: thinkled set <power|lid> [--animation ...] [--intensity ...] [--color ...] [--speed ...]\n";
            return 1;
        }
        const QString ledId = args[2];
        LedEffect eff = cfg.profile(ledId).idle;
        QString parseErr;
        if (!parseEffectFlags(args, 3, eff, &parseErr)) {
            err << parseErr << "\n";
            return 1;
        }
        cfg.profile(ledId).idle = eff;
        QString saveErr;
        if (!LedConfigStore::save(configPath, cfg, &saveErr)) {
            err << "Failed to save config: " << saveErr << "\n";
            return 1;
        }
        ThinkLedDaemon::sendIpcCommand({{"cmd", "reload"}}, nullptr, socketPath);
        if (json)
            out << QJsonDocument(eff.toJson()).toJson(QJsonDocument::Compact) << "\n";
        else
            out << "Updated " << ledId << " idle effect: " << eff.animation << " (" << eff.intensity << "%)\n";
        return 0;
    }

    if (cmd == QLatin1String("event")) {
        if (args.size() < 4 || (args[2] != QLatin1String("power") && args[2] != QLatin1String("lid"))
            || !LedConfigStore::orderedEventIds().contains(args[3])) {
            err << "Usage: thinkled event <power|lid> <event_id> [--enable|--disable] [--animation ...]\n"
                << "Events: " << LedConfigStore::orderedEventIds().join(", ") << "\n";
            return 1;
        }
        const QString ledId = args[2];
        const QString eventId = args[3];
        LedEffect eff = cfg.profile(ledId).events.value(eventId);
        QString parseErr;
        if (!parseEffectFlags(args, 4, eff, &parseErr)) {
            err << parseErr << "\n";
            return 1;
        }
        cfg.profile(ledId).events[eventId] = eff;
        QString saveErr;
        if (!LedConfigStore::save(configPath, cfg, &saveErr)) {
            err << "Failed to save config: " << saveErr << "\n";
            return 1;
        }
        ThinkLedDaemon::sendIpcCommand({{"cmd", "reload"}}, nullptr, socketPath);
        if (json)
            out << QJsonDocument(eff.toJson()).toJson(QJsonDocument::Compact) << "\n";
        else
            out << "Updated " << ledId << " event " << eventId << ": "
                << (eff.enabled ? eff.animation : QStringLiteral("disabled")) << "\n";
        return 0;
    }

    if (cmd == QLatin1String("test")) {
        if (args.size() < 3 || (args[2] != QLatin1String("power") && args[2] != QLatin1String("lid"))) {
            err << "Usage: thinkled test <power|lid> [--animation ...] [--duration <ms>]\n";
            return 1;
        }
        const QString ledId = args[2];
        LedEffect eff = cfg.profile(ledId).idle;
        eff.durationMs = 3000;
        QString parseErr;
        if (!parseEffectFlags(args, 3, eff, &parseErr)) {
            err << parseErr << "\n";
            return 1;
        }
        const int dur = eff.durationMs > 0 ? eff.durationMs : 3000;
        QJsonObject resp;
        if (ThinkLedDaemon::sendIpcCommand(
                {{"cmd", "test"}, {"led", ledId}, {"effect", eff.toJson()}, {"durationMs", dur}}, &resp, socketPath)) {
            if (json)
                out << QJsonDocument(resp).toJson(QJsonDocument::Compact) << "\n";
            else
                out << "Testing " << ledId << " via daemon (" << eff.animation << ")\n";
            return 0;
        }
        // Fallback: direct single-frame write if daemon is not running.
        QString writeErr;
        const AnimationFrame frame = LedHardware::computeFrame(eff, 0);
        if (!hw.applyFrame(cfg.profile(ledId).sysfsName, frame, eff, &writeErr)) {
            err << "Failed to write LED: " << writeErr << "\n";
            return 1;
        }
        out << "Applied directly to " << cfg.profile(ledId).sysfsName << "\n";
        return 0;
    }

    if (cmd == QLatin1String("trigger")) {
        if (args.size() < 3 || !LedConfigStore::orderedEventIds().contains(args[2])) {
            err << "Usage: thinkled trigger <event_id> [--duration <ms>]\n"
                << "Events: " << LedConfigStore::orderedEventIds().join(", ") << "\n";
            return 1;
        }
        const QString eventId = args[2];
        int dur = 3500;
        for (int i = 3; i + 1 < args.size(); ++i) {
            if (args[i] == QLatin1String("--duration"))
                dur = args[++i].toInt();
        }
        QJsonObject resp;
        if (!ThinkLedDaemon::sendIpcCommand({{"cmd", "trigger"}, {"event", eventId}, {"durationMs", dur}}, &resp,
                                            socketPath)) {
            err << "Daemon is not running. Start it with: systemctl --user start thinkled\n";
            return 1;
        }
        if (json)
            out << QJsonDocument(resp).toJson(QJsonDocument::Compact) << "\n";
        else
            out << "Triggered event: " << eventId << " (" << dur << " ms)\n";
        return 0;
    }

    err << "Unknown command: " << cmd << "\n";
    printUsage(err);
    return 1;
}

} // namespace ThinkLedCli
