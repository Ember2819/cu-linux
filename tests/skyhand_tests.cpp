#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QtTest>

#include "agentcursor.h"
#include "agentrunner.h"
#include "agentworkspaces.h"
#include "backend.h"
#include "computer.h"
#include "desktops.h"
#include "dither.h"
#include "instance.h"
#include "integration.h"
#include "mcpserver.h"
#include "modelcatalog.h"
#include "settings.h"
#include "shapes.h"
#include "translator.h"
#include "updater.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// QTest's keyClicks takes only widgets; a QML window gets its keys one by one.
void type(QWindow *window, const QString &text) {
    for (const QChar c : text)
        QTest::keyClick(window, c.toLatin1());
}

QByteArray read(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// A hyprctl that logs its arguments, one call per line, and answers "ok" (or
// an error when a `fail` file sits beside it), as Hyprland's does.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    const QByteArray dir = directory.toUtf8();
    write(command, "#!/bin/bash\necho \"$*\" >> '" + dir + "/hyprctl-calls'\nif [[ -f '" + dir
                       + "/fail' ]]; then echo 'error: no such workspace'; exit 0; fi\necho ok\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

// A stand-in for `omarchy dictation`: it logs its action to calls, and fails
// the way Omarchy's does when a `fail` file sits beside it.
QString fakeDictation(const QString &directory) {
    const QString command = directory + "/dictation";
    const QByteArray dir = directory.toUtf8();
    write(command, "#!/bin/bash\necho \"$1\" >> '" + dir + "/calls'\nif [[ -f '" + dir
                       + "/fail' ]]; then echo 'The selected dictation backend (hex) is not installed.' >&2; exit 1; fi\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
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
                // The arguments after the text, to the call's closing parenthesis.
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

} // namespace

class SkyhandTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { registerSkyhandTypes(); }

    void shapesAreTheApprovedSet() {
        QCOMPARE(Shapes::names(), (QStringList{"clover4", "clover8", "cookie12", "cookie4", "cookie6", "cookie9", "gem",
                                               "hexagon", "square", "triangle"}));
        for (const char *left : {"burst", "softBurst", "sunny", "flower", "pentagon", "pill", "circle"})
            QVERIFY2(!Shapes::exists(left) && Shapes::points(left).isEmpty(), qPrintable(left));
    }

    void shapesFillTheUnitSquare() {
        for (const QString &name : Shapes::names()) {
            const QVector<QPointF> pts = Shapes::points(name);
            QCOMPARE(pts.size(), Shapes::samples);
            qreal minX = 1, minY = 1, maxX = 0, maxY = 0;
            for (const QPointF &p : pts) {
                minX = std::min(minX, p.x());
                maxX = std::max(maxX, p.x());
                minY = std::min(minY, p.y());
                maxY = std::max(maxY, p.y());
            }
            QVERIFY2(minX >= -1e-9 && minY >= -1e-9 && maxX <= 1 + 1e-9 && maxY <= 1 + 1e-9, qPrintable(name));
            // Fitted: the longer side spans the square, and the shape is centered.
            QVERIFY2(qFuzzyCompare(std::max(maxX - minX, maxY - minY), 1.0), qPrintable(name));
            QVERIFY2(std::abs((minX + maxX) / 2 - 0.5) < 1e-9 && std::abs((minY + maxY) / 2 - 0.5) < 1e-9,
                     qPrintable(name));
        }
    }

    void shapesMorphPointForPoint() {
        const auto a = Shapes::points("cookie9"), b = Shapes::points("clover8");
        QCOMPARE(Shapes::morph(a, b, 0), a);
        QCOMPARE(Shapes::morph(a, b, 1), b);
        QCOMPARE(Shapes::morph(a, b, 0.5)[7], (a[7] + b[7]) / 2);
        // Springs overshoot; the outline doesn't.
        QCOMPARE(Shapes::morph(a, b, 1.2), b);
    }

    void shapeItemHitsOnlyInsideItsShape() {
        ShapeItem item;
        item.setSize({100, 100});
        item.setShape("clover4");
        QVERIFY(item.contains({50, 50}));
        QVERIFY(!item.contains({1, 1}));
        item.setShape("square");
        QVERIFY(item.contains({50, 50}));
    }

    void commandsReachTheCursorAndWorkspaces() {
        QTemporaryDir dir;
        Backend backend({});
        AgentCursor cursor;
        AgentWorkspaces workspaces(dir.filePath("state.json"), fakeHyprctl(dir.path()), {});
        backend.attach(&cursor, &workspaces);

        QVERIFY(backend.handleCommand("demo"));
        QVERIFY(cursor.active() && cursor.demoRunning());
        cursor.stopDemo();
        QVERIFY(!cursor.active());

        QVERIFY(backend.handleCommand("workspace new"));
        QCOMPARE(workspaces.names(), QStringList{"agent-1"});
        QVERIFY(backend.handleCommand("workspace close agent-1"));
        QVERIFY(workspaces.names().isEmpty());
        QTRY_COMPARE(lines(dir.filePath("hyprctl-calls")), 2);

        for (const char *bad : {"workspace", "workspace close", "workspace close 3", "workspace close agent-1; rm -rf ~",
                                "workspace new now", "demo please"})
            QVERIFY2(!backend.handleCommand(bad), bad);
        // Agent workspace commands don't pop the pill up when they start Skyhand.
        QVERIFY(!Backend::showsPill({"workspace", "new"}));
        QVERIFY(Backend::showsPill({"demo"}));
    }

    void cursorDemoLoopsAndGoesAway() {
        AgentCursor cursor;
        cursor.setArea({1000, 500});
        const auto script = cursor.demoScript();
        QCOMPARE(script.first().kind, AgentCursor::Step::ShowAt);
        QCOMPARE(script.last().kind, AgentCursor::Step::Hide);
        // It starts and ends beside the pill, on the right halfway down.
        QCOMPARE(script.first().point, QPointF(860, 250));
        QCOMPARE(script.last().point, script.first().point);
        int clicks = 0;
        for (const auto &step : script) {
            QVERIFY(QRectF(0, 0, 1000, 500).contains(step.point));
            clicks += step.kind == AgentCursor::Step::Click;
        }
        QCOMPARE(clicks, 3);

        QSignalSpy clicked(&cursor, &AgentCursor::clicked);
        QSignalSpy running(&cursor, &AgentCursor::demoRunningChanged);
        cursor.runDemo();
        QVERIFY(cursor.active());
        QTRY_VERIFY_WITH_TIMEOUT(!cursor.demoRunning(), 15000);
        QVERIFY(!cursor.active());
        QCOMPARE(clicked.count(), 3);
        QCOMPARE(running.count(), 2);
    }

    void cursorMovesAndClicksOnlyWhenShown() {
        AgentCursor cursor;
        QSignalSpy clicked(&cursor, &AgentCursor::clicked);
        cursor.moveTo(10, 20);
        cursor.click();
        QCOMPARE(clicked.count(), 0);
        cursor.showAt(100, 100);
        cursor.moveTo(300, 200);
        QCOMPARE(cursor.position(), QPointF(300, 200));
        cursor.click();
        QCOMPARE(clicked.count(), 1);
        QCOMPARE(clicked.at(0).at(0).toPointF(), QPointF(300, 200));
    }

    void agentWorkspacesAreHeldOpenAndListed() {
        QTemporaryDir dir;
        const QString state = dir.filePath("skyhand/agent-workspaces.json");
        AgentWorkspaces workspaces(state, fakeHyprctl(dir.path()), {});
        QCOMPARE(workspaces.create(), QString("agent-1"));
        QCOMPARE(workspaces.create(), QString("agent-2"));
        QTRY_COMPARE(lines(dir.filePath("hyprctl-calls")), 2);
        // The two calls run side by side, so they may land in either order.
        QStringList calls = QString::fromUtf8(read(dir.filePath("hyprctl-calls"))).split('\n', Qt::SkipEmptyParts);
        calls.sort();
        QCOMPARE(calls, (QStringList{"eval hl.workspace_rule({ workspace = \"name:agent-1\", persistent = true })",
                                     "eval hl.workspace_rule({ workspace = \"name:agent-2\", persistent = true })"}));

        // The bar reads the list from the state file.
        const QJsonArray listed = QJsonDocument::fromJson(read(state)).object().value("workspaces").toArray();
        QCOMPARE(listed.size(), 2);
        QCOMPARE(listed.at(1).toObject().value("name").toString(), QString("agent-2"));
        QCOMPARE(listed.at(1).toObject().value("number").toInt(), 2);

        // Closing one frees its number for the next.
        workspaces.close("agent-1");
        QTRY_COMPARE(lines(dir.filePath("hyprctl-calls")), 3);
        QVERIFY(read(dir.filePath("hyprctl-calls")).endsWith("name:agent-1\", persistent = false })\n"));
        QCOMPARE(workspaces.create(), QString("agent-1"));

        workspaces.focus("agent-2");
        // The calls run side by side, so they may land in either order.
        QTRY_COMPARE(lines(dir.filePath("hyprctl-calls")), 5);
        QVERIFY(read(dir.filePath("hyprctl-calls")).contains("dispatch hl.dsp.focus({ workspace = \"name:agent-2\" })\n"));
        QVERIFY(workspaces.problem().isEmpty());
    }

    void agentWorkspacesComeBackAfterARestart() {
        QTemporaryDir dir;
        const QString state = dir.filePath("agent-workspaces.json");
        QVERIFY(write(state, R"({"workspaces": [{"name": "agent-3"}, {"name": "agent-3; evil"}, {"name": "agent-5"}]})"));
        AgentWorkspaces workspaces(state, fakeHyprctl(dir.path()), {});
        QCOMPARE(workspaces.names(), (QStringList{"agent-3", "agent-5"}));
        QTRY_COMPARE(lines(dir.filePath("hyprctl-calls")), 2);
        QCOMPARE(workspaces.create(), QString("agent-1"));
        QTRY_COMPARE(lines(dir.filePath("hyprctl-calls")), 3);
    }

    void agentWorkspacesReturnAfterHyprlandReloads() {
        QTemporaryDir dir, hypr;
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        AgentWorkspaces workspaces(dir.filePath("state.json"), fakeHyprctl(dir.path()), events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        workspaces.create();
        QTRY_COMPARE(lines(dir.filePath("hyprctl-calls")), 1);

        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("workspacev2>>2,2\nconfigrel");
        hyprland->flush();
        QTest::qWait(150);
        QCOMPARE(lines(dir.filePath("hyprctl-calls")), 1);
        hyprland->write("oaded>>\n");
        hyprland->flush();
        QTRY_COMPARE(lines(dir.filePath("hyprctl-calls")), 2);
    }

    void agentWorkspacesSayWhatWentWrong() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("fail"), ""));
        AgentWorkspaces workspaces(dir.filePath("state.json"), fakeHyprctl(dir.path()), {});
        workspaces.create();
        QTRY_COMPARE(workspaces.problem(), QString("error: no such workspace"));
    }

    void showHideAndToggle() {
        Backend backend({});
        QSignalSpy shown(&backend, &Backend::shownChanged);
        QVERIFY(!backend.shown());
        backend.toggle();
        QVERIFY(backend.shown());
        backend.openDrawer();
        QVERIFY(backend.drawerOpen());
        // Hiding closes the drawer, so it returns closed.
        backend.toggle();
        QVERIFY(!backend.shown());
        QVERIFY(!backend.drawerOpen());
        QCOMPARE(shown.count(), 2);
    }

    void commandsDriveThePill() {
        Backend backend({});
        QSignalSpy quit(&backend, &Backend::quitRequested);
        QVERIFY(backend.handleCommand("prompt"));
        QVERIFY(backend.shown() && backend.drawerOpen());
        QVERIFY(backend.handleCommand("hide"));
        QVERIFY(!backend.shown());
        QVERIFY(backend.handleCommand("show"));
        QVERIFY(backend.shown() && !backend.drawerOpen());
        QVERIFY(backend.handleCommand("quit"));
        QCOMPARE(quit.count(), 1);
        QVERIFY(!backend.handleCommand("dance"));
    }

    void dictationTogglesTheDefaultBackend() {
        QTemporaryDir dir;
        Backend backend({fakeDictation(dir.path())});
        backend.toggleDictation();
        // The words land in the prompt, so it opens.
        QVERIFY(backend.shown() && backend.drawerOpen());
        QVERIFY(backend.listening());
        QTRY_COMPARE(lines(dir.filePath("calls")), 1);
        backend.toggleDictation();
        QVERIFY(!backend.listening());
        QTRY_COMPARE(lines(dir.filePath("calls")), 2);
        QCOMPARE(read(dir.filePath("calls")), QByteArray("toggle\ntoggle\n"));
        QVERIFY(backend.problem().isEmpty());
    }

    void closingTheDrawerStopsDictation() {
        QTemporaryDir dir;
        Backend backend({fakeDictation(dir.path())});
        backend.toggleDictation();
        backend.closeDrawer();
        QVERIFY(!backend.listening());
        QTRY_COMPARE(read(dir.filePath("calls")), QByteArray("toggle\nstop\n"));
    }

    void dictatedTextEndsListening() {
        QTemporaryDir dir;
        Backend backend({fakeDictation(dir.path())});
        backend.toggleDictation();
        backend.dictationArrived();
        QVERIFY(!backend.listening());
        QTRY_COMPARE(lines(dir.filePath("calls")), 1);
    }

    void dictationSaysWhatWentWrong() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("fail"), ""));
        Backend backend({fakeDictation(dir.path())});
        backend.toggleDictation();
        QTRY_COMPARE(backend.problem(), QString("The selected dictation backend (hex) is not installed."));
        QVERIFY(!backend.listening());
        backend.dismissProblem();
        QVERIFY(backend.problem().isEmpty());

        Backend missing({dir.filePath("no-such-command")});
        missing.toggleDictation();
        QTRY_VERIFY(missing.problem().startsWith(dir.filePath("no-such-command")));
        QVERIFY(!missing.listening());
    }

    void submitTrimsAndSkipsEmptyPrompts() {
        Backend backend({});
        QSignalSpy submitted(&backend, &Backend::promptSubmitted);
        backend.submit("   \n");
        QCOMPARE(submitted.count(), 0);
        backend.submit("  open my downloads \n");
        QCOMPARE(backend.lastPrompt(), QString("open my downloads"));
        QCOMPARE(submitted.count(), 1);
    }

    void inputRegionCoversTheRects() {
        Backend backend({});
        QSignalSpy changed(&backend, &Backend::inputRegionChanged);
        backend.setInputRegion({QRectF(10, 10, 20, 20), QRectF(100, 10, 5.5, 5)});
        QCOMPARE(backend.inputRegion(), QRegion(10, 10, 20, 20) + QRegion(100, 10, 6, 5));
        backend.setInputRegion({QRectF(10, 10, 20, 20), QRectF(100, 10, 5.5, 5)});
        QCOMPARE(changed.count(), 1);
    }

    void instanceHandsCommandsToTheRunningCopy() {
        QTemporaryDir dir;
        const QString path = dir.filePath("skyhand.sock");
        QVERIFY(!Instance::send(path, "toggle"));
        Instance instance(path);
        QVERIFY(instance.listen());
        QSignalSpy commands(&instance, &Instance::command);
        QVERIFY(Instance::send(path, "toggle"));
        QVERIFY(Instance::send(path, "hide"));
        QTRY_COMPARE(commands.count(), 2);
        QCOMPARE(commands.at(0).at(0).toString(), QString("toggle"));
        QCOMPARE(commands.at(1).at(0).toString(), QString("hide"));
        QVERIFY(Instance::send(path, "ask first line\nstop\nquit"));
        QTRY_COMPARE(commands.count(), 3);
        QCOMPARE(commands.at(2).at(0).toString(), QString("ask first line\nstop\nquit"));
    }

    void instanceTakesOverAStaleSocket() {
        QTemporaryDir dir;
        const QString path = dir.filePath("skyhand.sock");
        QVERIFY(write(path, ""));
        Instance instance(path);
        QVERIFY(instance.listen());
        QVERIFY(Instance::send(path, "show"));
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

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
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
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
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
                    // A form other than "other" may say its number in words.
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

    void settingsKeepWhatWasPicked() {
        QTemporaryDir dir;
        const QString file = dir.filePath("skyhand/settings.json");
        {
            Settings settings(file);
            QCOMPARE(settings.backend(), QString("codex"));
            QCOMPARE(settings.workplace(), QString("agent-workspace"));
            settings.setModel("  gpt-5.4 ");
            QCOMPARE(settings.model(), QString("gpt-5.4"));
            // A model belongs to its CLI, so switching clears it.
            settings.setBackend("opencode");
            QCOMPARE(settings.model(), QString());
            settings.setModel("opencode-go/kimi-k2.6");
            settings.setWorkplace("screen");
            settings.setBackend("gemini");
            settings.setWorkplace("moon");
        }
        Settings again(file);
        QCOMPARE(again.backend(), QString("opencode"));
        QCOMPARE(again.model(), QString("opencode-go/kimi-k2.6"));
        QCOMPARE(again.workplace(), QString("screen"));
        again.setBackend("claude");
        QCOMPARE(again.backend(), QString("claude"));
        QCOMPARE(again.model(), QString());
        Settings claude(file);
        QCOMPARE(claude.backend(), QString("claude"));
    }

    void actionPreferencesPersist() {
        QTemporaryDir dir;
        const auto file = dir.filePath("settings.json");
        Settings settings(file);
        QCOMPARE(settings.actionSpeed(), QString("balanced"));
        settings.setActionSpeed("fast");
        settings.setActionSpeed("bogus");
        settings.setInstructions("  Use Firefox.\nPrefer keyboard shortcuts.   ");
        Settings restored(file);
        QCOMPARE(restored.actionSpeed(), QString("fast"));
        QCOMPARE(restored.instructions(), QString("Use Firefox.\nPrefer keyboard shortcuts."));
        restored.setInstructions(QString(1500, 'a'));
        QCOMPARE(restored.instructions().size(), 1000);
    }

    void settingsKeepTheLook() {
        QTemporaryDir dir;
        const QString file = dir.filePath("skyhand/settings.json");
        {
            Settings settings(file);
            QCOMPARE(settings.appearance(), QString("system"));
            QCOMPARE(settings.palette(), QString("slate"));
            settings.setAppearance("dark");
            settings.setPalette("harbor");
            settings.setAppearance("sepia");
            settings.setPalette("neon");
        }
        Settings again(file);
        QCOMPARE(again.appearance(), QString("dark"));
        QCOMPARE(again.palette(), QString("harbor"));
    }

    void ditherBayerMatchesDither() {
        // Dither's web/src/core/bayer.js MATRIX, row by row.
        const int matrix[8][8] = {{0, 32, 8, 40, 2, 34, 10, 42},  {48, 16, 56, 24, 50, 18, 58, 26},
                                  {12, 44, 4, 36, 14, 46, 6, 38}, {60, 28, 52, 20, 62, 30, 54, 22},
                                  {3, 35, 11, 43, 1, 33, 9, 41},  {51, 19, 59, 27, 49, 17, 57, 25},
                                  {15, 47, 7, 39, 13, 45, 5, 37}, {63, 31, 55, 23, 61, 29, 53, 21}};
        for (int y = 0; y < 8; ++y)
            for (int x = 0; x < 8; ++x)
                QCOMPARE(Dither::bayer(x, y), matrix[y][x]);
        // The mask carries each cell's threshold as alpha, cells whole pixels.
        const QImage tile = DitherMask::tile(2);
        QCOMPARE(tile.size(), QSize(16, 16));
        QCOMPARE(qAlpha(tile.pixel(0, 0)), qAlpha(tile.pixel(1, 1)));
        QVERIFY(qAlpha(tile.pixel(0, 0)) < qAlpha(tile.pixel(2, 0)));
        QCOMPARE(qAlpha(tile.pixel(14, 14)), int(std::lround((21 + 0.5) / 64 * 255)));
    }

    void ditherDerivesItsModes() {
        Dither dither(nullptr, QFINDTESTDATA("../share/dither/dither.tokens.json"), QString());
        QCOMPARE(dither.palettes(), QStringList({"slate", "graphite", "moss", "dune", "plum", "harbor"}));
        QJsonObject slate;
        {
            QFile file(QFINDTESTDATA("../share/dither/dither.tokens.json"));
            QVERIFY(file.open(QIODevice::ReadOnly));
            slate = QJsonDocument::fromJson(file.readAll()).object()["color"].toObject()["palettes"].toObject()["slate"].toObject();
        }
        // As Dither's own build derives them, in its web/src/tokens.css.
        const auto black = Dither::modeColors(slate, "black");
        QCOMPARE(black.value("bg"), QColor("#000000"));
        QCOMPARE(black.value("surface"), QColor("#0B0E12"));
        QCOMPARE(black.value("onAccent"), QColor("#000000"));
        const auto soft = Dither::modeColors(slate, "soft");
        QCOMPARE(soft.value("bg"), QColor("#E6EAEF"));
        QCOMPARE(soft.value("surface"), QColor("#F1F3F6"));
        QCOMPARE(soft.value("hairlineStrong"), QColor("#A1ABB8"));
        QCOMPARE(soft.value("textTertiary"), QColor("#5C6778"));
        QCOMPARE(soft.value("accentWash"), QColor("#CDD6E0"));
        QCOMPARE(Dither::modeColors(slate, "dark").value("text"), QColor("#E6EAF0"));

        // Compose's stiffness and damping ratio, in SpringAnimation's steps.
        const QVariantMap snappy = dither.springs().value("snappy").toMap();
        QCOMPARE(snappy.value("spring").toDouble(), 0.016 * 520);
        QVERIFY(std::abs(snappy.value("damping").toDouble() - 0.016 * 2 * 0.82 * std::sqrt(520.0)) < 1e-9);
        for (const QVariant &spring : dither.springs())
            QVERIFY(spring.toMap().value("damping").toDouble() <= 1);

        const QFont overline = dither.font("overline");
        QCOMPARE(overline.family(), QString("Geist Mono"));
        QCOMPARE(overline.pixelSize(), 11);
        QCOMPARE(overline.capitalization(), QFont::AllUppercase);
        QCOMPARE(dither.font("title").weight(), QFont::Weight(600));
    }

    void ditherFollowsTheSettingsAndTheTheme() {
        QTemporaryDir dir;
        const QString current = dir.filePath("omarchy/current");
        QVERIFY(QDir().mkpath(current + "/theme"));
        auto writeTheme = [&](const QByteArray &colors) {
            QFile file(current + "/theme/colors.toml");
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            file.write(colors);
        };
        writeTheme("accent = \"#82FB9C\"\nbackground = \"#0B0C16\"\n");
        Settings settings(dir.filePath("settings.json"));
        Dither dither(&settings, QFINDTESTDATA("../share/dither/dither.tokens.json"), current);
        // A dark background makes a dark theme, as Omarchy decides it.
        QCOMPARE(dither.mode(), QString("dark"));
        QVERIFY(dither.dark());
        QCOMPARE(dither.color("bg"), QColor("#0B0E12"));

        QSignalSpy changed(&dither, &Dither::changed);
        settings.setAppearance("light");
        QCOMPARE(dither.mode(), QString("light"));
        QCOMPARE(changed.count(), 1);
        settings.setPalette("moss");
        QCOMPARE(dither.palette(), QString("moss"));
        QCOMPARE(dither.color("accent"), QColor("#3B5E48"));
        QCOMPARE(dither.swatch("dune"), QColor("#7A5532"));
        settings.setAppearance("black");
        QCOMPARE(dither.color("bg"), QColor("#000000"));

        // Following the system, a theme switch changes it live.
        settings.setAppearance("system");
        QVERIFY(dither.dark());
        writeTheme("mode = \"light\"\nbackground = \"#0B0C16\"\n");
        QTRY_VERIFY(!dither.dark());
        QFile::remove(current + "/theme/colors.toml");
        writeTheme("background = \"#FAFAFA\" # paper\n");
        QTRY_COMPARE(dither.mode(), QString("light"));

        bool known = true;
        QVERIFY(!Dither::omarchyLight(dir.filePath("nowhere"), &known));
        QVERIFY(!known);
        QVERIFY(QDir().mkpath(dir.filePath("marked")));
        QFile marked(dir.filePath("marked/colors.toml"));
        QVERIFY(marked.open(QIODevice::WriteOnly));
        marked.write("background = \"#101010\"\n");
        marked.close();
        QVERIFY(!Dither::omarchyLight(dir.filePath("marked")));
        QFile lightMode(dir.filePath("marked/light.mode"));
        QVERIFY(lightMode.open(QIODevice::WriteOnly));
        lightMode.close();
        QVERIFY(Dither::omarchyLight(dir.filePath("marked")));
    }

    void modelCatalogKnowsWhichModelsSee() {
        const QByteArray api = R"({
            "openai": {"models": {"gpt-5.4": {"modalities": {"input": ["text", "image"]}},
                                  "gpt-oss-120b": {"modalities": {"input": ["text"]}}}},
            "opencode-go": {"models": {"kimi-k2.6": {"modalities": {"input": ["text", "image"]}}}}
        })";
        const QHash<QString, bool> vision = ModelCatalog::parseCatalog(api);
        QCOMPARE(vision.size(), 3);
        QVERIFY(vision.value("openai/gpt-5.4"));
        QVERIFY(!vision.value("openai/gpt-oss-120b"));

        QTemporaryDir dir;
        QJsonObject compact;
        for (auto it = vision.begin(); it != vision.end(); ++it)
            compact.insert(it.key(), it.value());
        QVERIFY(write(dir.filePath("vision.json"), QJsonDocument(compact).toJson()));
        QDir(dir.path()).mkpath(".codex");
        QDir(dir.path()).mkpath(".config/opencode");
        QVERIFY(write(dir.filePath(".codex/config.toml"), "model = \"gpt-5.4\"\n[mcp_servers.x]\nmodel = \"no\"\n"));
        QVERIFY(write(dir.filePath(".config/opencode/opencode.json"),
                      "{\n  // the default\n  \"model\": \"opencode-go/kimi-k2.6#high\"\n}\n"));
        qputenv("CODEX_HOME", QByteArray());
        qunsetenv("CODEX_HOME");
        ModelCatalog models(dir.filePath("vision.json"), {}, dir.path());
        QVERIFY(models.revision() > 0);
        QCOMPARE(models.defaultModel("codex"), QString("gpt-5.4"));
        QCOMPARE(models.vision("codex", ""), QString("yes"));
        QCOMPARE(models.vision("codex", "gpt-oss-120b"), QString("no"));
        QCOMPARE(models.vision("codex", "o9-mystery"), QString("unknown"));
        // A variant after # is the same model.
        QCOMPARE(models.defaultModel("opencode"), QString("opencode-go/kimi-k2.6#high"));
        QCOMPARE(models.vision("opencode", ""), QString("yes"));
    }

    void modelCatalogKnowsClaudeModels() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("vision.json"), R"({"anthropic/claude-x-1":true,"anthropic/text-only":false,"openai/gpt-5.4":true})"));
        QDir(dir.path()).mkpath(".claude");
        qunsetenv("CLAUDE_CONFIG_DIR");
        ModelCatalog models(dir.filePath("vision.json"), {}, dir.path());
        // No settings.json: the CLI picks, and every Claude model sees.
        QCOMPARE(models.defaultModel("claude"), QString());
        QCOMPARE(models.vision("claude", ""), QString("yes"));
        QVERIFY(write(dir.filePath(".claude/settings.json"), "{\"theme\":\"dark\",\"model\":\"opus[1m]\"}"));
        QCOMPARE(models.defaultModel("claude"), QString("opus[1m]"));
        QCOMPARE(models.resolvedModel("claude", ""), QString("opus[1m]"));
        QCOMPARE(models.vision("claude", ""), QString("yes"));
        // CLAUDE_CONFIG_DIR moves the settings.
        QDir(dir.path()).mkpath("other");
        QVERIFY(write(dir.filePath("other/settings.json"), "{\"model\":\"haiku\"}"));
        qputenv("CLAUDE_CONFIG_DIR", dir.filePath("other").toUtf8());
        QCOMPARE(models.defaultModel("claude"), QString("haiku"));
        qunsetenv("CLAUDE_CONFIG_DIR");
        for (const char *name : {"fable", "sonnet", "haiku", "default", "best", "sonnet[1m]", "claude-opus-4-1", "claude-x-1[1m]"})
            QCOMPARE(models.vision("claude", name), QString("yes"));
        // Anything else is looked up as anthropic/<model>.
        QCOMPARE(models.vision("claude", "anthropic/text-only"), QString("no"));
        QCOMPARE(models.vision("claude", "text-only"), QString("no"));
        QCOMPARE(models.vision("claude", "gpt-5.4"), QString("unknown"));
        QCOMPARE(models.vision("claude", "mystery"), QString("unknown"));
    }

    void claudeSignInIsFound() {
        QTemporaryDir dir;
        Integration integration(dir.filePath("config"), dir.filePath("state.json"), {}, dir.filePath("share"));
        const QByteArray home = qgetenv("HOME");
        qputenv("HOME", dir.path().toUtf8());
        qunsetenv("ANTHROPIC_API_KEY");
        qunsetenv("CLAUDE_CODE_OAUTH_TOKEN");
        qunsetenv("CLAUDE_CONFIG_DIR");
        QVERIFY(!integration.claudeSignedIn());
        QVERIFY(write(dir.filePath(".claude.json"), "{\"numStartups\":3}"));
        QVERIFY(!integration.claudeSignedIn());
        QVERIFY(write(dir.filePath(".claude.json"), "{\"oauthAccount\":{\"emailAddress\":\"a@b.c\"}}"));
        QVERIFY(integration.claudeSignedIn());
        QVERIFY(QFile::remove(dir.filePath(".claude.json")));
        QVERIFY(!integration.claudeSignedIn());
        QDir(dir.path()).mkpath(".claude");
        QVERIFY(write(dir.filePath(".claude/.credentials.json"), "{}"));
        QVERIFY(integration.claudeSignedIn());
        QVERIFY(QFile::remove(dir.filePath(".claude/.credentials.json")));
        qputenv("CLAUDE_CODE_OAUTH_TOKEN", "t");
        QVERIFY(integration.claudeSignedIn());
        qunsetenv("CLAUDE_CODE_OAUTH_TOKEN");
        qputenv("ANTHROPIC_API_KEY", "k");
        QVERIFY(integration.claudeSignedIn());
        qunsetenv("ANTHROPIC_API_KEY");
        qputenv("HOME", home);
    }

    void mcpServerListsAndForwardsTools() {
        QStringList calls;
        auto forward = [&](const QString &tool, const QJsonObject &arguments) {
            calls << tool + " " + QString::number(arguments.value("x").toInt());
            return toolText("Clicked.");
        };
        const QJsonObject init = McpServer::handle(
            QJsonObject{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"},
                        {"params", QJsonObject{{"protocolVersion", "2025-03-26"}}}},
            forward);
        QCOMPARE(init.value("result").toObject().value("protocolVersion").toString(), QString("2025-03-26"));
        QVERIFY(McpServer::handle(QJsonObject{{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}}, forward)
                    .isEmpty());

        const QJsonArray tools =
            McpServer::handle(QJsonObject{{"jsonrpc", "2.0"}, {"id", 2}, {"method", "tools/list"}}, forward)
                .value("result").toObject().value("tools").toArray();
        QStringList names;
        for (const QJsonValue &tool : tools)
            names << tool.toObject().value("name").toString();
        QCOMPARE(names, (QStringList{"screenshot", "zoom", "highlight", "wait", "move_mouse", "left_click",
                                     "double_click", "scroll", "key", "right_click", "drag", "type", "launch_app"}));

        const QJsonArray guide = McpServer::handle({{"id", 5}, {"method", "tools/list"}}, forward, true)
                                     .value("result").toObject().value("tools").toArray();
        QStringList safeNames;
        for (const auto &tool : guide)
            safeNames << tool.toObject()["name"].toString();
        QCOMPARE(safeNames, (QStringList{"screenshot", "zoom", "highlight", "wait"}));

        const QJsonObject call = McpServer::handle(
            QJsonObject{{"jsonrpc", "2.0"}, {"id", "c"}, {"method", "tools/call"},
                        {"params", QJsonObject{{"name", "left_click"}, {"arguments", QJsonObject{{"x", 40}, {"y", 9}}}}}},
            forward);
        QCOMPARE(calls, QStringList{"left_click 40"});
        QCOMPARE(call.value("id").toString(), QString("c"));
        QCOMPARE(call.value("result").toObject().value("isError").toBool(), false);

        const QJsonObject unknown =
            McpServer::handle(QJsonObject{{"jsonrpc", "2.0"}, {"id", 3}, {"method", "sampling/x"}}, forward);
        QCOMPARE(unknown.value("error").toObject().value("code").toInt(), -32601);
    }

    void mcpServerReachesSkyhandOverTheControlSocket() {
        QTemporaryDir dir;
        QLocalServer server;
        QVERIFY(server.listen(dir.filePath("control.sock")));
        connect(&server, &QLocalServer::newConnection, this, [&server] {
            QLocalSocket *socket = server.nextPendingConnection();
            connect(socket, &QLocalSocket::readyRead, socket, [socket] {
                const QJsonObject request = QJsonDocument::fromJson(socket->readLine()).object();
                const QString text = request.value("token").toString() + " " + request.value("tool").toString();
                socket->write(QJsonDocument(toolText(text)).toJson(QJsonDocument::Compact) + '\n');
                socket->disconnectFromServer();
            });
        });
        QJsonObject result;
        QThread *thread = QThread::create([&] {
            result = McpServer::forward(dir.filePath("control.sock"), "t0k", "screenshot", {});
        });
        thread->start();
        QTRY_VERIFY(thread->isFinished());
        delete thread;
        QCOMPARE(result.value("content").toArray().first().toObject().value("text").toString(), QString("t0k screenshot"));
        // Nothing listening is a tool error, not a hang.
        result = McpServer::forward(dir.filePath("nobody.sock"), "t0k", "screenshot", {});
        QVERIFY(result.value("isError").toBool());
    }

    void agentRunsOnlyWithItsToken() {
        QTemporaryDir dir;
        Settings settings(dir.filePath("settings.json"));
        ModelCatalog models(dir.filePath("vision.json"), {}, dir.path());
        AgentWorkspaces workspaces(dir.filePath("state.json"), fakeHyprctl(dir.path()), {});
        AgentCursor cursor;
        AgentRunner agent(&settings, &models, &workspaces, &cursor, fakeHyprctl(dir.path()));
        QJsonObject result;
        agent.request(QJsonObject{{"token", "guess"}, {"tool", "screenshot"}}, [&](const QJsonObject &r) { result = r; });
        QVERIFY(result.value("isError").toBool());
    }

    void agentRefusesModelsThatCantSee() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("vision.json"), R"({"openai/gpt-oss-120b": false, "openai/gpt-5.4": true})"));
        Settings settings(dir.filePath("settings.json"));
        ModelCatalog models(dir.filePath("vision.json"), {}, dir.path());
        AgentWorkspaces workspaces(dir.filePath("state.json"), fakeHyprctl(dir.path()), {});
        AgentCursor cursor;
        AgentRunner agent(&settings, &models, &workspaces, &cursor, fakeHyprctl(dir.path()));
        settings.setModel("gpt-oss-120b");
        agent.start("open firefox");
        QVERIFY(!agent.running());
        QVERIFY(agent.problem().contains("gpt-oss-120b"));
        settings.setModel("mystery-1");
        agent.start("open firefox");
        QVERIFY(!agent.running());
        QVERIFY(agent.problem().contains("mystery-1"));
    }

    void agentHandlesInterruptions() {
        QTemporaryDir dir;
        Settings settings(dir.filePath("settings.json"));
        ModelCatalog models(dir.filePath("vision.json"), {}, dir.path());
        AgentWorkspaces workspaces(dir.filePath("state.json"), fakeHyprctl(dir.path()), {});
        AgentCursor cursor;
        AgentRunner agent(&settings, &models, &workspaces, &cursor, fakeHyprctl(dir.path()));
        agent.setMode("guide");
        QCOMPARE(agent.targetFor("in the background"), QString("screen"));
        agent.start("show me the menu");
        QVERIFY(agent.running() && agent.onScreen());
        agent.pause();
        QVERIFY(agent.running() && agent.paused());
        agent.setMode("agent-workspace");
        QCOMPARE(agent.mode(), QString("guide"));
        agent.start("just the first step");
        QVERIFY(agent.running() && !agent.paused());
        agent.stop();
        QVERIFY(!agent.running() && !agent.paused());
        QTest::qWait(100);
        QVERIFY(agent.problem().isEmpty());
        agent.startOver();
        QVERIFY(agent.mode().isEmpty());
        QCOMPARE(agent.targetFor("work in the background"), QString("agent-workspace"));
    }

    void agentInfersWhereToWork() {
        QCOMPARE(AgentRunner::inferWorkplace("open firefox and find flights", "agent-workspace"), QString("agent-workspace"));
        QCOMPARE(AgentRunner::inferWorkplace("summarize this page", "agent-workspace"), QString("screen"));
        QCOMPARE(AgentRunner::inferWorkplace("Click the blue button on my screen", "agent-workspace"), QString("screen"));
        QCOMPARE(AgentRunner::inferWorkplace("in its own workspace, check the weather", "screen"), QString("agent-workspace"));
        QCOMPARE(AgentRunner::inferWorkplace("do it in the background while I work", "screen"), QString("agent-workspace"));
        QCOMPARE(AgentRunner::inferWorkplace("check the weather", "screen"), QString("screen"));
    }

    void agentCommandLines() {
        const QByteArray toml = "[tui]\nx = 1\n[mcp_servers.computer_use]\ncommand = \"a\"\n[mcp_servers.browse]\n"
                                "[mcp_servers.browse.env]\n[mcp_servers.\"quoted\"]\n";
        QCOMPARE(AgentRunner::codexMcpServers(toml), (QStringList{"computer_use", "browse", "quoted"}));

        const QStringList codex = AgentRunner::codexArguments("gpt-5.4", "/bin/sky\"hand", "abc", {"browse"});
        QCOMPARE(codex.mid(0, 5), (QStringList{"exec", "--json", "--skip-git-repo-check", "-c", "sandbox_mode=\"read-only\""}));
        QVERIFY(codex.contains("gpt-5.4"));
        QVERIFY(codex.contains("mcp_servers.skyhand.command=\"/bin/sky\\\"hand\""));
        QVERIFY(codex.contains(QString("mcp_servers.skyhand.args=[\"mcp\", \"--run\", \"abc\", \"--socket\", \"%1\"]")
                                   .arg(AgentRunner::controlSocket())));
        QVERIFY(codex.contains("mcp_servers.browse.enabled=false"));
        QCOMPARE(codex.last(), QString("-"));
        QVERIFY(!AgentRunner::codexArguments("", "s", "t", {}).contains("-m"));
        // A follow-up resumes the conversation by its id.
        const QStringList resume = AgentRunner::codexArguments("", "s", "t", {}, "0199-thread");
        QCOMPARE(resume.mid(0, 2), (QStringList{"exec", "resume"}));
        QCOMPARE(resume.mid(resume.size() - 2), (QStringList{"0199-thread", "-"}));
        QCOMPARE(AgentRunner::opencodeArguments("", "ses_1").mid(5), (QStringList{"--session", "ses_1"}));

        QCOMPARE(AgentRunner::opencodeArguments("opencode-go/kimi-k2.6"),
                 (QStringList{"run", "--format", "json", "--auto", "--standalone", "-m", "opencode-go/kimi-k2.6"}));
        QCOMPARE(AgentRunner::opencodeMcpServers("{\n // mine\n \"mcp\": {\"servers\": {\"browse\": {\"type\": \"local\"}}}}"),
                 QStringList{"browse"});
        QCOMPARE(AgentRunner::opencodeMcpServers(R"({"mcp": {"old": {"type": "local"}, "skyhand": {}}})"), QStringList{"old"});
        const QJsonObject config =
            QJsonDocument::fromJson(AgentRunner::opencodeConfig("/bin/skyhand", "abc", {"browse"})).object();
        const QJsonObject servers = config.value("mcp").toObject().value("servers").toObject();
        QCOMPARE(servers.value("browse").toObject().value("enabled").toBool(true), false);
        QCOMPARE(servers.value("skyhand").toObject().value("command").toArray(),
                 (QJsonArray{"/bin/skyhand", "mcp", "--run", "abc", "--socket", AgentRunner::controlSocket()}));
        QCOMPARE(config.value("permission").toObject().value("bash").toString(), QString("deny"));

        const QStringList claude = AgentRunner::claudeArguments("", "{}");
        QCOMPARE(claude.mid(0, 4), (QStringList{"-p", "--output-format", "stream-json", "--verbose"}));
        QVERIFY(claude.contains("--strict-mcp-config"));
        QCOMPARE(claude.mid(claude.indexOf("--allowedTools"), 4),
                 (QStringList{"--allowedTools", "mcp__skyhand", "--permission-mode", "dontAsk"}));
        QVERIFY(!claude.contains("--model"));
        QVERIFY(!claude.contains("--resume"));
        // --tools "" is its own argument, and an option follows each
        // variadic one, so no value is swallowed.
        QCOMPARE(claude.value(claude.indexOf("--tools") + 1), QString(""));
        QVERIFY(claude.value(claude.indexOf("--tools") + 2).startsWith("--"));
        QCOMPARE(claude.value(claude.indexOf("--mcp-config") + 1), QString("{}"));
        QVERIFY(claude.value(claude.indexOf("--mcp-config") + 2).startsWith("--"));
        QVERIFY(claude.value(claude.indexOf("--allowedTools") + 2).startsWith("--"));
        QCOMPARE(AgentRunner::claudeArguments("sonnet", "{}").mid(claude.size()), (QStringList{"--model", "sonnet"}));
        QCOMPARE(AgentRunner::claudeArguments("", "{}", "abc-123").mid(claude.size()), (QStringList{"--resume", "abc-123"}));
        const QStringList both = AgentRunner::claudeArguments("opus", "{}", "abc-123");
        QCOMPARE(both.mid(claude.size()), (QStringList{"--model", "opus", "--resume", "abc-123"}));
        const QJsonObject mcp =
            QJsonDocument::fromJson(AgentRunner::claudeMcpConfig("/bin/skyhand", "abc")).object().value("mcpServers").toObject();
        QCOMPARE(mcp.keys(), QStringList{"skyhand"});
        const QJsonObject server = mcp.value("skyhand").toObject();
        QCOMPARE(server.value("type").toString(), QString("stdio"));
        QCOMPARE(server.value("command").toString(), QString("/bin/skyhand"));
        QCOMPARE(server.value("args").toArray(),
                 (QJsonArray{"mcp", "--run", "abc", "--socket", AgentRunner::controlSocket()}));

        QVERIFY(AgentRunner::instructions("open firefox", true).endsWith("open firefox"));
        QVERIFY(AgentRunner::instructions("x", false).contains("user's own screen"));
        QVERIFY(AgentRunner::followUp("now add 5", true, false).endsWith("now add 5"));
        QVERIFY(!AgentRunner::followUp("now add 5", true, false).contains("desktop of your own"));
        QVERIFY(AgentRunner::followUp("now add 5", true, true).contains("desktop of your own"));
    }

    void agentEventsGiveTheAnswer() {
        auto codex = [](const char *line) { return AgentRunner::parseEvent("codex", line); };
        QCOMPARE(codex(R"({"type":"item.completed","item":{"id":"i","type":"agent_message","text":" Done. "}})").answer,
                 QString("Done."));
        QCOMPARE(codex(R"({"type":"item.completed","item":{"type":"reasoning","text":"hm"}})").answer, QString());
        QCOMPARE(codex(R"({"type":"thread.started","thread_id":"0199-abc"})").session, QString("0199-abc"));
        QCOMPARE(codex(R"({"type":"turn.failed","error":{"message":"quota"}})").error, QString("quota"));
        QCOMPARE(codex(R"({"type":"error","message":"stream"})").error, QString("stream"));
        auto opencode = [](const char *line) { return AgentRunner::parseEvent("opencode", line); };
        QCOMPARE(opencode(R"({"type":"text","sessionID":"ses_9","part":{"type":"text","text":"Opened it."}})").answer,
                 QString("Opened it."));
        QCOMPARE(opencode(R"({"type":"step_start","sessionID":"ses_9","part":{}})").session, QString("ses_9"));
        QCOMPARE(opencode(R"({"type":"error","error":{"name":"APIError","data":{"message":"no key"}}})").error,
                 QString("no key"));
        QCOMPARE(opencode("not json").answer, QString());
        auto claude = [](const char *line) { return AgentRunner::parseEvent("claude", line); };
        QCOMPARE(claude(R"({"type":"system","subtype":"init","session_id":"s-1","tools":[]})").session, QString("s-1"));
        QCOMPARE(claude(R"({"type":"system","subtype":"hook_started","session_id":"s-1"})").session, QString());
        QCOMPARE(claude(R"({"type":"assistant","message":{"content":[{"type":"text","text":" Opening "},{"type":"tool_use","name":"x"},{"type":"text","text":"it. "}]}})").answer,
                 QString("Opening it."));
        QCOMPARE(claude(R"({"type":"assistant","message":{"content":[{"type":"tool_use","name":"x"}]}})").answer, QString());
        const AgentRunner::Event done =
            claude(R"({"type":"result","subtype":"success","is_error":false,"result":" Done. ","session_id":"s-1"})");
        QCOMPARE(done.answer, QString("Done."));
        QCOMPARE(done.session, QString("s-1"));
        QCOMPARE(done.error, QString());
        QCOMPARE(claude(R"({"type":"result","subtype":"success","is_error":true,"result":"Credit balance too low"})").error,
                 QString("Credit balance too low"));
        QCOMPARE(claude(R"({"type":"result","subtype":"error_during_execution","is_error":true,"errors":["a","b"]})").error,
                 QString("a\nb"));
        const AgentRunner::Event turns = claude(R"({"type":"result","subtype":"error_max_turns","is_error":true})");
        QCOMPARE(turns.error, QString("error_max_turns"));
        QCOMPARE(turns.answer, QString());
        QCOMPARE(claude("not json").answer, QString());
    }

    void desktopsMeasureScreens() {
        const QByteArray monitors = R"([
            {"name":"DP-1","x":0,"y":0,"width":2560,"height":1440,"scale":1.0,"transform":0,"focused":false},
            {"name":"eDP-1","x":2560,"y":0,"width":2880,"height":1800,"scale":2.0,"transform":0,"focused":true},
            {"name":"HDMI-A-1","x":4000,"y":0,"width":1920,"height":1080,"scale":1.0,"transform":1,"focused":false}
        ])";
        Screen screen;
        QVERIFY(Desktops::parseMonitors(monitors, &screen));
        QCOMPARE(screen.output, QString("eDP-1"));
        QCOMPARE(screen.geometry, QRect(2560, 0, 1440, 900));
        QCOMPARE(screen.layout, QRect(0, 0, 5080, 1920));
        QCOMPARE(Desktops::parseSwayOutputs(R"([{"name":"WL-1","rect":{"x":0,"y":0,"width":1700,"height":1000}}])"),
                 QRect(0, 0, 1700, 1000));
        QVERIFY(Desktops::swayConfig("/run/x/info").contains("\"$WAYLAND_DISPLAY\" \"$SWAYSOCK\" > \"/run/x/info.tmp\""));
    }

    void computerMapsScreenshotPixels() {
        QCOMPARE(Computer::imageSize(QSize(2560, 1440)), QSize(1280, 720));
        QCOMPARE(Computer::imageSize(QSize(1200, 800)), QSize(1200, 800));
        QCOMPARE(Computer::tools().size(), 13);
        QJsonObject result;
        Computer computer;
        computer.call("left_click", QJsonObject{{"x", 1}, {"y", 1}}, [&](const QJsonObject &r) { result = r; });
        QVERIFY(result.value("isError").toBool());
    }

    void guideCannotInjectInput() {
        Computer computer;
        Screen screen;
        screen.geometry = screen.layout = QRect(-1600, 100, 1600, 900);
        screen.display = "deliberately-not-a-display";
        QString error;
        QVERIFY(computer.begin(screen, nullptr, &error, true));
        QCOMPARE(computer.toGlobal({200, 180}), QPointF(-1350, 325));
        for (const auto &definition : Computer::tools()) {
            const auto name = definition.toObject()["name"].toString();
            if (QStringList{"screenshot", "wait", "zoom", "highlight"}.contains(name))
                continue;
            QJsonObject result;
            computer.call(name, {}, [&](const QJsonObject &reply) { result = reply; });
            QVERIFY(result["isError"].toBool());
            QVERIFY(result["content"].toArray().at(0).toObject()["text"].toString().contains("Guide mode"));
        }
        bool called = false;
        computer.call("wait", {{"ms", 100}}, [&](const QJsonObject &) { called = true; });
        computer.end();
        QVERIFY(computer.begin(screen, nullptr, &error, true));
        QTest::qWait(160);
        QVERIFY(!called);
    }

    void keyboardChordsAreValidated() {
        QCOMPARE(Computer::keyArguments("Ctrl+Shift+Z"), (QStringList{"-M", "ctrl", "-M", "shift", "-k", "z"}));
        QCOMPARE(Computer::keyArguments("Enter"), (QStringList{"-k", "Return"}));
        QCOMPARE(Computer::keyArguments("Alt+Left"), (QStringList{"-M", "alt", "-k", "Left"}));
        for (const auto &bad : {"Ctrl+", "Ctrl+Ctrl+x", "ctrl+abc", "-s", "ctrl+a+b", "Shift"})
            QVERIFY(Computer::keyArguments(bad).isEmpty());
        QCOMPARE(Computer::imageSize(QSize(1440, 2560)), QSize(900, 1600));
    }

    void computerFindsApps() {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("a");
        QDir(dir.path()).mkpath("b");
        QVERIFY(write(dir.filePath("a/org.gnome.Calculator.desktop"),
                      "[Desktop Entry]\nType=Application\nName=Calculator\nExec=gnome-calculator %U\n"
                      "[Desktop Action new]\nName=New\nExec=wrong\n"));
        QVERIFY(write(dir.filePath("a/btop.desktop"), "[Desktop Entry]\nType=Application\nName=btop++\nExec=btop\nTerminal=true\n"));
        QVERIFY(write(dir.filePath("a/hidden.desktop"), "[Desktop Entry]\nName=Firefox Hidden\nExec=nope\nHidden=true\n"));
        QVERIFY(write(dir.filePath("b/firefox.desktop"), "[Desktop Entry]\nType=Application\nName=Firefox\nExec=firefox --new-window %u\n"));
        QVERIFY(write(dir.filePath("b/org.gnome.Calculator.desktop"), "[Desktop Entry]\nName=Calculator\nExec=shadowed\n"));
        const QStringList dirs{dir.filePath("a"), dir.filePath("b")};
        QString found;
        QCOMPARE(Computer::findApp("calculator", dirs, &found), QString("gnome-calculator"));
        QCOMPARE(found, QString("Calculator"));
        QCOMPARE(Computer::findApp("Firefox", dirs), QString("firefox --new-window"));
        QCOMPARE(Computer::findApp("calc", dirs), QString("gnome-calculator"));
        QCOMPARE(Computer::findApp("btop", dirs), QString("xdg-terminal-exec btop"));
        QCOMPARE(Computer::findApp("photoshop", dirs), QString());
        QVERIFY(write(dir.filePath("a/calc-extra.desktop"), "[Desktop Entry]\nName=Calculator Plus\nExec=other\n"));
        QCOMPARE(Computer::findApp("calc", dirs), QString());
        QCOMPARE(Computer::findApp("calc-extra", dirs), QString("other"));

        QCOMPARE(Computer::isolateBrowser("chromium --new-window", "/p"),
                 QString("chromium --new-window --user-data-dir=\"/p/chromium\" --no-first-run --no-default-browser-check --ozone-platform=wayland"));
        QVERIFY(Computer::isolateBrowser("firefox", dir.path()).contains("--no-remote --profile"));
        QVERIFY(read(dir.filePath("firefox/user.js")).contains("browser.aboutwelcome.enabled"));
        QCOMPARE(Computer::isolateBrowser("gnome-calculator", "/p"), QString("gnome-calculator"));
    }

    void integrationFindsAndPicksShortcuts() {
        const QByteArray binds = R"([
            {"modmask": 64, "key": "H", "description": "Skyhand"},
            {"modmask": 68, "key": "H", "description": "Hardware menu"},
            {"modmask": 64, "key": "SPACE", "description": "Launcher"}
        ])";
        QCOMPARE(Integration::boundShortcut(binds, "Skyhand"), QString("SUPER + H"));
        QCOMPARE(Integration::boundShortcut(binds, "Nothing"), QString());
        QCOMPARE(Integration::freeShortcut(binds, {"SUPER + H", "SUPER + CTRL + H", "SUPER + ALT + H"}),
                 QString("SUPER + ALT + H"));
    }

    void integrationAddsAShortcutToBindings() {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("config/hypr");
        QVERIFY(write(dir.filePath("config/hypr/bindings.lua"), "-- mine\n"));
        // A hyprctl whose binds have SUPER + H taken, and that logs reloads.
        QVERIFY(write(dir.filePath("binds.json"), R"([{"modmask": 64, "key": "H", "description": "Hide"}])"));
        const QString hyprctl = dir.filePath("hyprctl");
        QVERIFY(write(hyprctl, "#!/bin/bash\nif [[ $1 == binds ]]; then cat '" + dir.filePath("binds.json").toUtf8()
                                   + "'; else echo \"$*\" >> '" + dir.filePath("calls").toUtf8() + "'; fi\n"));
        QFile::setPermissions(hyprctl, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        Integration integration(dir.filePath("config"), dir.filePath("state.json"), hyprctl, dir.filePath("share"));
        QVERIFY(integration.firstRun());
        QCOMPARE(integration.shortcut(), QString());
        integration.addShortcut();
        const QByteArray bindings = read(dir.filePath("config/hypr/bindings.lua"));
        QVERIFY(bindings.startsWith("-- mine\n"));
        QVERIFY(bindings.contains("o.bind(\"SUPER + ALT + H\", \"Skyhand\", { launch = \"skyhand toggle\" })"));
        QVERIFY(bindings.contains("o.bind(\"SUPER + SHIFT + H\", \"Skyhand prompt\", { launch = \"skyhand prompt\" })"));
        QVERIFY(QFileInfo::exists(dir.filePath("config/hypr/bindings.lua.bak.skyhand")));
        QCOMPARE(read(dir.filePath("calls")), QByteArray("reload\n"));
        // Once Hyprland has it, it's what the settings show.
        QVERIFY(write(dir.filePath("binds.json"), R"([{"modmask": 72, "key": "H", "description": "Skyhand"}])"));
        integration.refresh();
        QTRY_COMPARE(integration.shortcut(), QString("SUPER + ALT + H"));
    }

    void integrationPutsTheBarWidgetInPlaceOnce() {
        if (QStandardPaths::findExecutable("omarchy").isEmpty())
            QSKIP("needs Omarchy");
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("share/shell/skyhand.agents/i18n");
        QVERIFY(write(dir.filePath("share/shell/skyhand.agents/manifest.json"), "{}"));
        QVERIFY(write(dir.filePath("share/shell/skyhand.agents/i18n/en.json"), "{}"));
        const QString target = dir.filePath("config/omarchy/plugins/skyhand.agents");
        {
            Integration integration(dir.filePath("config"), dir.filePath("state.json"), {}, dir.filePath("share"));
            integration.setUpBarWidget("1.0.0");
        }
        QVERIFY(QFileInfo::exists(target + "/i18n/en.json"));
        // Removed by the user, it stays removed, even after an update.
        QDir(target).removeRecursively();
        Integration again(dir.filePath("config"), dir.filePath("state.json"), {}, dir.filePath("share"));
        QVERIFY(!again.firstRun());
        again.setUpBarWidget("1.1.0");
        QVERIFY(!QFileInfo::exists(target));
    }

    void updaterReadsReleases() {
        QVERIFY(Updater::newer("0.10.0", "0.9.3"));
        QVERIFY(!Updater::newer("0.2.0", "0.2.0"));
        const QByteArray json =
            "{\"tag_name\": \"v0.3.0\", \"html_url\": \"https://github.com/o/r/releases/tag/v0.3.0\", \"assets\": ["
            "{\"name\": \"skyhand-0.3.0-1-aarch64.pkg.tar.zst\", \"browser_download_url\": \"https://x/arm\"},"
            "{\"name\": \"skyhand-0.3.0-1-x86_64.pkg.tar.zst\", \"browser_download_url\": \"https://x/amd\","
            " \"digest\": \"sha256:abc\"}]}";
        const Updater::Release release = Updater::parseRelease(json, "x86_64");
        QCOMPARE(release.version, QString("0.3.0"));
        QCOMPARE(release.download, QString("https://x/amd"));
        QCOMPARE(release.digest, QString("sha256:abc"));
        QVERIFY(!Updater::parseRelease(json, "riscv64").valid());
        QVERIFY(!Updater::parseRelease("{\"tag_name\": \"v9.0.0\", \"prerelease\": true, \"assets\": []}").valid());
    }

    void updaterChecksGitHub() {
        // A stand-in for GitHub's API, answering each request with the next reply.
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QList<QByteArray> replies{
            "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",
        };
        const QByteArray release =
            QJsonDocument(QJsonObject{
                              {"tag_name", "v99.0.0"},
                              {"html_url", "https://x"},
                              {"assets", QJsonArray{QJsonObject{
                                             {"name", "skyhand-99.0.0-1-" + Updater::currentArch() + ".pkg.tar.zst"},
                                             {"browser_download_url", "https://x/p"}}}}})
                .toJson(QJsonDocument::Compact);
        replies << "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                       + QByteArray::number(release.size()) + "\r\nConnection: close\r\n\r\n" + release;
        replies << replies.last();
        QStringList paths;
        connect(&server, &QTcpServer::newConnection, this, [&] {
            QTcpSocket *socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                const QByteArray request = socket->readAll();
                paths << QString::fromLatin1(request.split(' ').value(1));
                socket->write(replies.takeFirst());
                socket->disconnectFromHost();
            });
        });
        QTemporaryDir dir;
        Settings settings(dir.filePath("settings.json"));
        const QString api = QString("http://127.0.0.1:%1").arg(server.serverPort());
        Updater updater(&settings, "someone/skyhand", api, true);
        QCOMPARE(updater.state(), QString("idle"));
        updater.check();
        QTRY_COMPARE(updater.state(), QString("none"));
        QCOMPARE(paths.first(), QString("/repos/someone/skyhand/releases/latest"));
        updater.check();
        QTRY_COMPARE(updater.state(), QString("available"));
        QCOMPARE(updater.latest(), QString("99.0.0"));
        // Built from source, a package can't replace it.
        Updater source(&settings, "someone/skyhand", api, false);
        source.check();
        QTRY_COMPARE(source.state(), QString("source"));
    }

    void windowOpensTheDrawerAndSends() {
        // A temp language, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Backend backend({fakeDictation(dir.path())});
        AgentCursor cursor;
        AgentWorkspaces workspaces(dir.filePath("state.json"), fakeHyprctl(dir.path()), {});
        backend.attach(&cursor, &workspaces);
        Settings settings(dir.filePath("settings.json"));
        ModelCatalog models(dir.filePath("vision.json"), {}, dir.path());
        AgentRunner agent(&settings, &models, &workspaces, &cursor, fakeHyprctl(dir.path()));
        Integration integration(dir.filePath("config"), dir.filePath("integration.json"), {}, dir.filePath("share"));
        Updater updater(&settings, "someone/skyhand", {}, true);
        // Light, whatever the desktop's theme, until the test picks dark.
        settings.setAppearance("light");
        Dither dither(&settings, ":/dither/dither.tokens.json", QString());
        Dither::share(&dither);

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.rootContext()->setContextProperty("agentCursor", &cursor);
        engine.rootContext()->setContextProperty("workspaces", &workspaces);
        engine.rootContext()->setContextProperty("settings", &settings);
        engine.rootContext()->setContextProperty("models", &models);
        engine.rootContext()->setContextProperty("agent", &agent);
        engine.rootContext()->setContextProperty("integration", &integration);
        engine.rootContext()->setContextProperty("updater", &updater);
        engine.rootContext()->setContextProperty("lookMode", false);
        engine.load(QUrl("qrc:/Main.qml"));
        engine.load(QUrl("qrc:/CursorOverlay.qml"));
        QCOMPARE(engine.rootObjects().size(), 2);
        auto *cursorWindow = qobject_cast<QQuickWindow *>(engine.rootObjects().at(1));
        QVERIFY(cursorWindow && !cursorWindow->isVisible());
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(!window->isVisible());

        backend.show();
        QVERIFY(window->isVisible());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        // The pill springs in from the edge.
        QTRY_VERIFY(std::abs(window->property("reveal").toReal() - 1) < 0.01);
        QTest::qWait(300);
        // Only the pill takes the pointer while the drawer is closed.
        auto *pill = item(window->contentItem(), "pill");
        QVERIFY(pill);
        QVERIFY(backend.inputRegion().boundingRect().contains(pill->mapRectToScene(pill->boundingRect()).toAlignedRect()));
        QVERIFY(!backend.inputRegion().contains(QPoint(20, 20)));

        // The text button opens the drawer, and the pointer region grows to it.
        auto *textButton = item(window->contentItem(), "textButton");
        QVERIFY(textButton);
        QTest::mouseClick(window, Qt::LeftButton, {}, textButton->mapToScene({28, 28}).toPoint());
        QTRY_VERIFY(backend.drawerOpen());
        auto *drawer = item(window->contentItem(), "drawer");
        QTRY_VERIFY(drawer->isVisible());
        QTRY_VERIFY(backend.inputRegion().contains(QPoint(int(drawer->property("openX").toReal()) + 10,
                                                          int(drawer->property("openY").toReal()) + 10)));

        // Typing goes to the prompt, and Enter sends it.
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *prompt = item(window->contentItem(), "prompt");
        QVERIFY(prompt);
        QTRY_VERIFY(prompt->hasActiveFocus());
        type(window, "open my downloads");
        QCOMPARE(prompt->property("text").toString(), QString("open my downloads"));
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(backend.lastPrompt(), QString("open my downloads"));
        QCOMPARE(prompt->property("text").toString(), QString());

        // Shift+Enter is a new line, not a send.
        type(window, "a");
        QTest::keyClick(window, Qt::Key_Return, Qt::ShiftModifier);
        QCOMPARE(prompt->property("text").toString(), QString("a\n"));

        // The pill's buttons open an agent workspace and the settings, and
        // the cursor's overlay comes and goes with the cursor.
        auto click = [&](const char *name) {
            auto *button = item(window->contentItem(), name);
            QVERIFY(button);
            QTest::mouseClick(window, Qt::LeftButton, {},
                              button->mapToScene({button->width() / 2, button->height() / 2}).toPoint());
        };
        QTRY_VERIFY(drawer->property("p").toReal() > 0.99);
        click("mode-guide");
        QCOMPARE(agent.mode(), QString("guide"));
        click("mode-agent-workspace");
        QCOMPARE(agent.mode(), QString("agent-workspace"));
        cursor.highlight(QPointF(12, 14), "Open this menu");
        QTRY_VERIFY(cursorWindow->isVisible());
        QVERIFY(!cursor.active());
        QVERIFY(item(cursorWindow->contentItem(), "highlight")->isVisible());
        click("workspaceButton");
        QVERIFY(cursor.label().isEmpty());
        QVERIFY(workspaces.names().isEmpty());
        click("workspaceButton");
        QCOMPARE(workspaces.names(), QStringList{"agent-1"});
        cursor.runDemo();
        QVERIFY(cursor.demoRunning());
        QTRY_VERIFY(cursorWindow->isVisible());
        QCOMPARE(cursor.area(), QSizeF(cursorWindow->size()));
        // The drawn pointer starts where the cursor appeared and follows it.
        auto *pointer = item(cursorWindow->contentItem(), "agentPointer");
        QVERIFY(pointer);
        const QPointF home = cursor.demoScript().first().point;
        QCOMPARE(QPointF(pointer->x(), pointer->y()), home);
        QTRY_VERIFY_WITH_TIMEOUT(QLineF(QPointF(pointer->x(), pointer->y()), home).length() > 100, 3000);
        cursor.stopDemo();
        QVERIFY(!cursor.demoRunning());
        QTRY_VERIFY_WITH_TIMEOUT(!cursorWindow->isVisible(), 5000);
        // Offscreen, showing the overlay took focus, which on Wayland it can't.
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // Settings pop out in place of the prompt, and pick the agent and
        // where it works.
        click("settingsButton");
        QVERIFY(backend.settingsOpen());
        QVERIFY(!backend.drawerOpen());
        QTRY_VERIFY(!drawer->isVisible());
        auto *settingsDrawer = item(window->contentItem(), "settingsDrawer");
        QTRY_VERIFY(settingsDrawer->isVisible());
        QTRY_VERIFY(settingsDrawer->property("p").toReal() > 0.99);
        QTRY_VERIFY(backend.inputRegion().contains(QPoint(int(settingsDrawer->property("openX").toReal()) + 10,
                                                          int(settingsDrawer->property("openY").toReal()) + 10)));
        QTest::qWait(400);
        click("chip-opencode");
        QCOMPARE(settings.backend(), QString("opencode"));
        click("chip-screen");
        QCOMPARE(settings.workplace(), QString("screen"));
        QCOMPARE(item(window->contentItem(), "visionStatus")->property("text").toString(),
                 QString("Not in the model catalog, so Skyhand can't tell whether it sees."));
        settings.setBackend("codex");
        QCOMPARE(item(window->contentItem(), "visionStatus")->property("text").toString(),
                 QString("Sees images, so it can use the screen."));

        click("chip-actions");
        QTRY_VERIFY(item(window->contentItem(), "preferences")->isVisible());
        QTest::qWait(400);
        click("chip-fast");
        QCOMPARE(settings.actionSpeed(), QString("fast"));
        click("preferences");
        type(window, "use firefox");
        // The app page has the shortcut, starting at login and updates.
        click("chip-app");
        QTRY_VERIFY(item(window->contentItem(), "shortcutNote")->isVisible());
        QCOMPARE(settings.instructions(), QString("use firefox"));
        QVERIFY(item(window->contentItem(), "addShortcut")->isVisible());
        QTest::qWait(300);
        click("startAtLogin");
        QVERIFY(integration.startAtLogin());
        QVERIFY(QFileInfo::exists(dir.filePath("config/autostart/skyhand.desktop")));
        click("startAtLogin");
        QVERIFY(!integration.startAtLogin());
        QVERIFY(item(window->contentItem(), "updateStatus")->property("text").toString().startsWith("Skyhand " SKYHAND_VERSION));
        click("autoUpdates");
        QVERIFY(!settings.checkUpdates());

        // The look page switches to dark, and to another palette, at once.
        // Each page springs to its own height, so clicks wait for it to settle.
        // A spring passes through its target on the way, so the height alone
        // can look settled mid-bounce: wait until it has held still too.
        auto settled = [&] {
            const qreal before = settingsDrawer->height();
            QTest::qWait(120);
            return std::abs(settingsDrawer->height() - before) < 0.05
                   && std::abs(settingsDrawer->height() - settingsDrawer->property("openHeight").toReal()) < 0.5;
        };
        click("chip-look");
        QTRY_VERIFY(item(window->contentItem(), "appearanceChips")->isVisible());
        QTRY_VERIFY(settled());
        click("chip-dark");
        QCOMPARE(settings.appearance(), QString("dark"));
        QVERIFY(dither.dark());
        QVERIFY(!item(window->contentItem(), "appearanceNote")->isVisible());
        QTRY_VERIFY(settled());
        click("palette-harbor");
        QCOMPARE(settings.palette(), QString("harbor"));
        QCOMPARE(item(window->contentItem(), "paletteName")->property("text").toString(), QString("Harbor, from Dither"));
        QCOMPARE(item(window->contentItem(), "send")->property("fill").value<QColor>(), dither.color("accent"));
        click("chip-system");
        QVERIFY(item(window->contentItem(), "appearanceNote")->isVisible());

        // Escape closes the drawer, and hide slides the pill away and unmaps it.
        QTest::keyClick(window, Qt::Key_Escape);
        QVERIFY(!backend.settingsOpen());
        QTRY_VERIFY(!settingsDrawer->isVisible());
        auto *hideButton = item(window->contentItem(), "hideButton");
        QTest::mouseClick(window, Qt::LeftButton, {}, hideButton->mapToScene({20, 20}).toPoint());
        QVERIFY(!backend.shown());
        QTRY_VERIFY_WITH_TIMEOUT(!window->isVisible(), 5000);

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(SkyhandTests)
#include "skyhand_tests.moc"
