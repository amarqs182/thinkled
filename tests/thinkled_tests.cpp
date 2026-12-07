#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "cli.h"
#include "daemon.h"
#include "ledconfig.h"
#include "ledhardware.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

void createMockSysfs(const QString &root) {
    QDir(root).mkpath("tpacpi::power");
    QDir(root).mkpath("tpacpi::lid_logo_dot");
    QDir(root).mkpath("rgb::test");
    write(root + "/tpacpi::power/brightness", "0\n");
    write(root + "/tpacpi::power/max_brightness", "255\n");
    write(root + "/tpacpi::lid_logo_dot/brightness", "0\n");
    write(root + "/tpacpi::lid_logo_dot/max_brightness", "255\n");
    write(root + "/rgb::test/brightness", "0\n");
    write(root + "/rgb::test/max_brightness", "255\n");
    write(root + "/rgb::test/multi_intensity", "0 0 0\n");
}

} // namespace

class ThinkLEDTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void configRoundTripsAtomically() {
        QTemporaryDir dir;
        const QString cfgPath = dir.filePath("thinkled/config.json");
        AppConfig cfg = AppConfig::defaults();
        cfg.power.idle.animation = "pulse";
        cfg.power.idle.intensity = 65;
        cfg.power.idle.color = "#00E676";
        cfg.lid.events["fingerprint_needed"].animation = "sos";

        QString err;
        QVERIFY2(LedConfigStore::save(cfgPath, cfg, &err), qPrintable(err));
        const AppConfig loaded = LedConfigStore::load(cfgPath, &err);
        QVERIFY(err.isEmpty());
        QCOMPARE(loaded, cfg);
    }

    void hardwareProbesAndAnimatesMockSysfs() {
        QTemporaryDir dir;
        createMockSysfs(dir.path());
        LedHardware hw(dir.path());

        const LedHardwareInfo power = hw.probe("tpacpi::power");
        QVERIFY(power.exists);
        QVERIFY(power.writable);
        QCOMPARE(power.hardwareColor, QString("white"));
        QVERIFY(!power.supportsColor);
        QVERIFY(!power.supportsHardwareDimming);

        const LedHardwareInfo lid = hw.probe("tpacpi::lid_logo_dot");
        QCOMPARE(lid.hardwareColor, QString("red"));

        const LedHardwareInfo rgb = hw.probe("rgb::test");
        QVERIFY(rgb.supportsColor);
        QCOMPARE(rgb.hardwareColor, QString("rgb"));

        LedEffect solid{true, "solid", 50, "#00FF00", 500, 0};
        const AnimationFrame fSolid = LedHardware::computeFrame(solid, 0);
        QVERIFY(fSolid.lit);
        QVERIFY(hw.applyFrame("rgb::test", fSolid, solid));
        QCOMPARE(hw.readBrightness("rgb::test"), 128);

        LedEffect off{true, "off", 100, "#FFFFFF", 500, 0};
        QVERIFY(!LedHardware::computeFrame(off, 100).lit);

        LedEffect blink{true, "blink_fast", 50, "#FFFFFF", 200, 0};
        QVERIFY(LedHardware::computeFrame(blink, 10).lit);
        QVERIFY(!LedHardware::computeFrame(blink, 180).lit);
    }

    void daemonPrioritizesFingerprintEventsAndIpc() {
        QTemporaryDir dir;
        createMockSysfs(dir.path());
        const QString cfgPath = dir.filePath("config.json");
        const QString sockPath = dir.filePath("thinkled.sock");

        ThinkLedDaemon daemon(cfgPath, dir.path(), sockPath);
        QVERIFY(daemon.start(false));
        QCOMPARE(daemon.resolveEffect("power").animation, QString("solid"));

        // Fingerprint prompt activates fingerprint_needed immediately.
        daemon.onVerifyFingerSelected("right-index-finger");
        QCOMPARE(daemon.resolveEffect("power").animation, QString("blink_fast"));
        QCOMPARE(daemon.resolveEffect("lid").animation, QString("blink_fast"));

        // Match clears fingerprint_needed and triggers transient confirmation.
        daemon.onVerifyStatus("verify-match", true);
        QVERIFY(!daemon.activeEvents().contains("fingerprint_needed"));
        QCOMPARE(daemon.resolveEffect("power").animation, QString("double_flash"));

        // IPC ping & trigger work over local socket (client runs off the server's thread).
        bool pingOk = false;
        bool triggerOk = false;
        QThread *client = QThread::create([&] {
            pingOk = ThinkLedDaemon::isDaemonRunning(sockPath);
            QJsonObject resp;
            triggerOk = ThinkLedDaemon::sendIpcCommand(
                {{"cmd", "trigger"}, {"event", "notification"}, {"durationMs", 500}}, &resp, sockPath);
        });
        client->start();
        QTRY_VERIFY(client->isFinished());
        client->wait();
        delete client;
        QVERIFY(pingOk);
        QVERIFY(triggerOk);
        QVERIFY(daemon.activeEvents().contains("notification"));
    }

    void cliUpdatesConfigAndReportsStatus() {
        QTemporaryDir dir;
        createMockSysfs(dir.path());
        const QString cfgPath = dir.filePath("config.json");
        const QString sockPath = dir.filePath("missing.sock");

        QCOMPARE(ThinkLedCli::run({"thinkled", "set", "lid", "--animation", "heartbeat", "--intensity", "75"},
                                  cfgPath, dir.path(), sockPath),
                 0);
        QCOMPARE(ThinkLedCli::run({"thinkled", "event", "power", "battery_low", "--enable", "--animation", "sos"},
                                  cfgPath, dir.path(), sockPath),
                 0);

        const AppConfig loaded = LedConfigStore::load(cfgPath);
        QCOMPARE(loaded.lid.idle.animation, QString("heartbeat"));
        QCOMPARE(loaded.lid.idle.intensity, 75);
        QVERIFY(loaded.power.events["battery_low"].enabled);
        QCOMPARE(loaded.power.events["battery_low"].animation, QString("sos"));
    }

    void backendTracksDirtyStateAndSaves() {
        QTemporaryDir dir;
        createMockSysfs(dir.path());
        const QString cfgPath = dir.filePath("config.json");
        const QString sockPath = dir.filePath("missing.sock");

        Backend backend(cfgPath, dir.path(), sockPath);
        QVERIFY(!backend.dirty());
        backend.setIdleProperty("animation", "pulse");
        QVERIFY(backend.dirty());
        backend.setIdleProperty("animation", "solid");
        QVERIFY(!backend.dirty());

        backend.setIdleProperty("animation", "heartbeat");
        QVERIFY(backend.save());
        QVERIFY(!backend.dirty());
        QCOMPARE(LedConfigStore::load(cfgPath).power.idle.animation, QString("heartbeat"));
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void englishCatalogListsEveryString() {
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        QTemporaryDir dir;
        createMockSysfs(dir.path());
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(dir.filePath("config.json"), dir.path(), dir.filePath("missing.sock"));

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        auto *header = item(window->contentItem(), "ledHeaderTitle");
        QVERIFY(header);
        QCOMPARE(header->property("text").toString(), QString("Fingerprint / Power"));

        // Press '2' to switch to Lid logo dot.
        QTest::keyClick(window, '2');
        QTRY_COMPARE(backend.selectedLed(), QString("lid"));
        QCOMPARE(header->property("text").toString(), QString("Lid logo dot"));

        // Press Tab to switch to Events mode.
        QTest::keyClick(window, Qt::Key_Tab);
        QTRY_COMPARE(window->property("mode").toInt(), 1);

        // Save button uses accentForeground on highlighted background when dirty.
        backend.setIdleProperty("animation", "pulse");
        auto *saveBtn = item(window->contentItem(), "saveButton");
        QVERIFY(saveBtn);
        QTRY_VERIFY(saveBtn->property("enabled").toBool());
        QCOMPARE(saveBtn->property("contentItem").value<QQuickItem *>()->property("color").value<QColor>(),
                 theme.accentForeground());

        // Help popup opens with '?' and closes with Escape.
        auto *help = window->findChild<QObject *>("help");
        QVERIFY(help);
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(ThinkLEDTests)
#include "thinkled_tests.moc"
