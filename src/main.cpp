// skyhand — a floating pill on the side of the screen for asking the computer
// to do things, by voice or by typing. An agent (Codex, OpenCode or Claude) does them
// with Skyhand's tools, on a desktop of its own or on the user's screen.

#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QSocketNotifier>
#include <QTimer>
#include <QUrl>

#include <LayerShellQt/Window>

#include <cstdio>
#include <cstring>
#include <unistd.h>

#include "agentcursor.h"
#include "agentrunner.h"
#include "agentworkspaces.h"
#include "backend.h"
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

const char *usage = "Usage: skyhand [command]\n"
                    "\n"
                    "  show                      Show the pill (the default), starting Skyhand if it isn't running\n"
                    "  toggle                    Show the pill, or hide it if it's showing (for a keybinding)\n"
                    "  prompt                    Show the pill with the prompt drawer open, ready to type\n"
                    "  ask <prompt>              Give the agent a prompt, as if typed into the drawer\n"
                    "  guide <prompt>            Point out controls on your screen without sending input\n"
                    "  settings                  Show the pill with the settings drawer open\n"
                    "  pause | resume            Take over or continue the current task\n"
                    "  stop                      Stop the agent that's running\n"
                    "  hide                      Hide the pill; Skyhand keeps running\n"
                    "  demo                      Run the agent cursor around the screen (debugging)\n"
                    "  workspace new             Open a new agent workspace, without switching to it\n"
                    "  workspace focus agent-N   Switch to an agent workspace\n"
                    "  workspace close agent-N   Close an agent workspace\n"
                    "  quit                      Quit Skyhand\n";

// The pill sits over every window, fullscreen ones included, on the right edge
// of the screen the compositor picks (the focused one), and takes the keyboard
// only while the prompt drawer is open.
void makeOverlay(QQuickWindow *window, Backend *backend) {
    auto *layer = LayerShellQt::Window::get(window);
    layer->setScope("skyhand");
    layer->setLayer(LayerShellQt::Window::LayerOverlay);
    layer->setAnchors(LayerShellQt::Window::AnchorRight);
    layer->setMargins({0, 0, 14, 0});
    layer->setExclusiveZone(0);
    layer->setWantsToBeOnActiveScreen(true);
    layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);

    // A drawer must have the keyboard the moment it opens, both to type in
    // and for dictation to type into, so it grabs it exclusively; once it has
    // it, it lets go to on-demand. Held exclusively, Hyprland would keep
    // pulling the focus (and the pointer) back to the drawer whenever the
    // user clicked into another window.
    auto *release = new QTimer(window);
    release->setSingleShot(true);
    release->setInterval(400);
    QObject::connect(release, &QTimer::timeout, window, [backend, layer] {
        if (backend->wantsKeyboard())
            layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityOnDemand);
    });
    QObject::connect(window, &QWindow::activeChanged, window, [window, release] {
        if (window->isActive())
            release->start(0);
    });
    QObject::connect(backend, &Backend::keyboardChanged, window, [window, backend, layer, release] {
        if (backend->wantsKeyboard()) {
            layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityExclusive);
            window->requestActivate();
            release->start(400);
        } else {
            release->stop();
            layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
        }
    });
}

// The agent's cursor draws on a transparent layer over the whole screen, bars
// included, that never takes the pointer or the keyboard.
void makeCursorOverlay(QQuickWindow *window) {
    auto *layer = LayerShellQt::Window::get(window);
    layer->setScope("skyhand-cursor");
    layer->setLayer(LayerShellQt::Window::LayerOverlay);
    layer->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop | LayerShellQt::Window::AnchorBottom
                                                    | LayerShellQt::Window::AnchorLeft
                                                    | LayerShellQt::Window::AnchorRight));
    layer->setExclusiveZone(-1);
    layer->setWantsToBeOnActiveScreen(true);
    layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
}

// `skyhand cursor-host`: the agent's cursor on an agent desktop, drawn by a
// copy of Skyhand running on that desktop's display, which the main copy
// tells where to point, one line at a time on stdin: show x y, move x y,
// click, hide. It ends when its stdin does.
int runCursorHost(int argc, char *argv[]) {
    QGuiApplication app(argc, argv);
    app.setApplicationName("skyhand");
    app.setDesktopFileName("skyhand");
    registerSkyhandTypes();
    AgentCursor cursor;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("agentCursor", &cursor);
    engine.rootContext()->setContextProperty("lookMode", false);
    engine.load(QUrl("qrc:/CursorOverlay.qml"));
    auto *window = engine.rootObjects().isEmpty() ? nullptr : qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    if (!window)
        return 1;
    if (QGuiApplication::platformName().startsWith("wayland"))
        makeCursorOverlay(window);

    QSocketNotifier input(STDIN_FILENO, QSocketNotifier::Read);
    QByteArray buffer;
    QObject::connect(&input, &QSocketNotifier::activated, &app, [&] {
        char chunk[4096];
        const ssize_t n = ::read(STDIN_FILENO, chunk, sizeof(chunk));
        if (n <= 0) {
            QCoreApplication::quit();
            return;
        }
        buffer.append(chunk, n);
        qsizetype newline;
        while ((newline = buffer.indexOf('\n')) >= 0) {
            const QStringList words = QString::fromUtf8(buffer.left(newline)).split(' ', Qt::SkipEmptyParts);
            buffer.remove(0, newline + 1);
            const QString verb = words.value(0);
            if (verb == "show" && words.size() == 3)
                cursor.showAt(words[1].toDouble(), words[2].toDouble());
            else if (verb == "move" && words.size() == 3)
                cursor.moveTo(words[1].toDouble(), words[2].toDouble());
            else if (verb == "click")
                cursor.click();
            else if (verb == "hide")
                cursor.hide();
        }
    });
    return app.exec();
}

} // namespace

int main(int argc, char *argv[]) {
    QStringList words;
    for (int i = 1; i < argc; ++i)
        words << QString::fromLocal8Bit(argv[i]);
    if (words.isEmpty())
        words << "show";
    // Modes the agent's side of Skyhand runs in, not meant to be typed.
    // The agent CLI may hand its MCP servers a bare environment, without
    // XDG_RUNTIME_DIR, so the socket comes on the command line.
    if (words.size() == 5 && (words[0] == "mcp" || words[0] == "mcp-guide") && words[1] == "--run" && words[3] == "--socket")
        return McpServer::run(words[4], words[2], words[0] == "mcp-guide");
    if (words.size() == 1 && words[0] == "cursor-host")
        return runCursorHost(argc, argv);
    const QString command = words.join(' ');
    if (command == "--help" || command == "-h" || command == "help") {
        std::fputs(usage, stdout);
        return 0;
    }
    if (command == "--version") {
        std::puts("skyhand " SKYHAND_VERSION);
        return 0;
    }
    if (!Backend::validCommand(words)) {
        std::fputs(usage, stderr);
        return 2;
    }

    // `omarchy agent look app` draws the window offscreen to look at it; that
    // copy must neither hand off to nor take over from a running one.
    const bool look = qEnvironmentVariableIsSet("OMARCHY_LOOK_SCREENSHOT");
    if (!look) {
        if (Instance::send(Instance::defaultPath(), command.toUtf8()))
            return 0;
        // Nothing running, so nothing to hide or quit.
        if (command == "hide" || command == "pause" || command == "resume" || command == "stop" || command == "quit")
            return 0;
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName("skyhand");
    app.setApplicationVersion(SKYHAND_VERSION);
    app.setDesktopFileName("skyhand");
    app.setWindowIcon(QIcon::fromTheme("skyhand", QIcon(":/skyhand.svg")));
    // Hiding the window is not quitting: Skyhand waits for the keybinding.
    app.setQuitOnLastWindowClosed(false);

    Instance instance;
    if (!look && !instance.listen())
        qWarning("skyhand: can't listen on %s; `skyhand toggle` won't reach this copy", qPrintable(instance.path()));

    Translator translator;
    app.installTranslator(&translator);

    registerSkyhandTypes();
    Backend backend;
    AgentCursor cursor;
    // The offscreen look shouldn't reach the user's Hyprland.
    AgentWorkspaces workspaces(look ? QString() : AgentWorkspaces::defaultStateFile(), look ? QString() : "hyprctl",
                               look ? QString() : AgentWorkspaces::defaultEventSocket());
    backend.attach(&cursor, &workspaces);

    Settings settings(look ? QString() : Settings::defaultFile());
    // The look, light or dark, follows the settings and the desktop's theme.
    Dither dither(&settings);
    Dither::share(&dither);
    ModelCatalog models(ModelCatalog::defaultCacheFile(), look ? QString() : "https://models.dev/api.json");
    AgentRunner agent(&settings, &models, &workspaces, &cursor, look ? QString() : "hyprctl");
    QObject::connect(&backend, &Backend::promptSubmitted, &agent, &AgentRunner::start);
    QObject::connect(&backend, &Backend::guideRequested, &agent, [&agent](const QString &prompt) {
        agent.stop();
        agent.setMode("guide");
        agent.start(prompt);
    });
    QObject::connect(&backend, &Backend::pauseRequested, &agent, &AgentRunner::pause);
    QObject::connect(&backend, &Backend::resumeRequested, &agent, &AgentRunner::resume);
    QObject::connect(&backend, &Backend::stopRequested, &agent, &AgentRunner::stop);
    // Typing on the user's screen, the agent's keys must reach the window
    // under its pointer, not the pill's prompt.
    auto followAgent = [&] {
        const bool controlling = agent.running() && agent.onScreen() && !agent.paused();
        backend.setAgentOnScreen(controlling);
        if (controlling) {
            backend.closeDrawer();
            backend.closeSettings();
        }
    };
    QObject::connect(&agent, &AgentRunner::runningChanged, &backend, followAgent);
    QObject::connect(&agent, &AgentRunner::pausedChanged, &backend, followAgent);
    // Opening a drawer while Skyhand uses the foreground hands the keyboard
    // back to the user before a correction or dictation reaches the prompt.
    auto takeOver = [&] {
        if (agent.running() && agent.onScreen() && (backend.drawerOpen() || backend.settingsOpen()))
            agent.pause();
    };
    QObject::connect(&backend, &Backend::drawerOpenChanged, &agent, takeOver);
    QObject::connect(&backend, &Backend::settingsOpenChanged, &agent, takeOver);
    // Finishing while the drawer is shut, the agent says how it went in a
    // notification, since nobody's looking at the pill.
    QObject::connect(&agent, &AgentRunner::runningChanged, &backend, [&agent, &backend, look] {
        if (look || agent.running() || backend.drawerOpen())
            return;
        const QString text = agent.problem().isEmpty() ? agent.answer() : agent.problem();
        if (!text.isEmpty())
            QProcess::startDetached("notify-send", {"--app-name=Skyhand", "--icon=skyhand", "Skyhand", text.left(400)});
    });

    Integration integration(look ? QString() : Integration::defaultConfigHome(),
                            look ? QString() : Integration::defaultStateFile(), look ? QString() : "hyprctl");
    Updater updater(&settings, SKYHAND_UPDATE_REPO, look ? QString() : "https://api.github.com");
    // Updated, the new copy takes over: this one quits and a moment later
    // the new one starts, once this one's socket is gone.
    QObject::connect(&updater, &Updater::restartRequested, &app, [] {
        QProcess::startDetached("sh", {"-c", "sleep 1; exec skyhand show"});
        QCoreApplication::quit();
    });
    const bool firstRun = integration.firstRun();
    if (!look)
        integration.setUpBarWidget(SKYHAND_VERSION);

    // Closing an agent workspace ends what runs on it.
    QObject::connect(&workspaces, &AgentWorkspaces::closed, &agent, [&agent](const QString &name) {
        if (agent.running() && agent.workspace() == name)
            agent.stop();
        agent.desktops()->stop(name);
    });

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("agentCursor", &cursor);
    engine.rootContext()->setContextProperty("workspaces", &workspaces);
    engine.rootContext()->setContextProperty("settings", &settings);
    engine.rootContext()->setContextProperty("models", &models);
    engine.rootContext()->setContextProperty("agent", &agent);
    engine.rootContext()->setContextProperty("integration", &integration);
    engine.rootContext()->setContextProperty("updater", &updater);
    engine.rootContext()->setContextProperty("lookMode", look);
    engine.load(QUrl("qrc:/Main.qml"));
    engine.load(QUrl("qrc:/CursorOverlay.qml"));
    if (engine.rootObjects().size() != 2)
        return 1;
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().at(0));
    auto *cursorWindow = qobject_cast<QQuickWindow *>(engine.rootObjects().at(1));
    if (!window || !cursorWindow)
        return 1;

    // Before the windows are first shown, or they become ordinary windows.
    if (QGuiApplication::platformName().startsWith("wayland")) {
        makeOverlay(window, &backend);
        makeCursorOverlay(cursorWindow);
    }
    // Only the pill and an open drawer take the pointer; clicks and scrolling
    // anywhere else in the window go to whatever is underneath. The region is
    // first worked out while the window loads, before this connection, so it
    // is applied here too; and each time the window maps it gets a new
    // surface, which starts out taking input everywhere, so it goes on again.
    auto applyRegion = [window, &backend] {
        if (backend.inputRegion().isEmpty())
            return;
        // Qt skips a mask equal to the last one, which a new surface never
        // got; a different one first makes it go through.
        window->setMask(QRegion(0, 0, 1, 1));
        window->setMask(backend.inputRegion());
    };
    QObject::connect(&backend, &Backend::inputRegionChanged, window, [window](const QRegion &region) {
        window->setMask(region);
    });
    QObject::connect(window, &QWindow::visibleChanged, window, [applyRegion](bool visible) {
        if (visible)
            QTimer::singleShot(0, applyRegion);
    });
    applyRegion();
    QObject::connect(&backend, &Backend::quitRequested, &app, &QCoreApplication::quit);
    QObject::connect(&instance, &Instance::command, &backend, &Backend::handleCommand);

    // Starting up, a toggle shows the pill; a workspace command leaves it hidden.
    if (Backend::showsPill(words))
        backend.show();
    if (words[0] != "toggle")
        backend.handleCommand(command);
    // The first time, the settings come out, to pick an agent and set up a
    // shortcut.
    if (firstRun && (words[0] == "show" || words[0] == "toggle"))
        backend.openSettings();

    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        // `skyhand demo` looks at the cursor overlay rather than the pill.
        QQuickWindow *shown = words[0] == "demo" ? cursorWindow : window;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [shown, shot] {
            shown->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
