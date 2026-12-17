#include "desktops.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QTimer>

#include <cmath>
#include <unistd.h>

#include "agentworkspaces.h"

namespace {

// Single quotes for a sh word.
QString shellQuote(const QString &text) {
    QString quoted = text;
    quoted.replace('\'', "'\\''");
    return '\'' + quoted + '\'';
}

// Double quotes for a Lua string.
QString luaQuote(const QString &text) {
    QString quoted = text;
    quoted.replace('\\', "\\\\").replace('"', "\\\"");
    return '"' + quoted + '"';
}

} // namespace

Desktops::Desktops(AgentWorkspaces *workspaces, const QString &hyprctl, QObject *parent)
    : QObject(parent), m_workspaces(workspaces), m_hyprctl(hyprctl) {}

QString Desktops::runtimeDirectory() {
    QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (runtime.isEmpty())
        runtime = QDir::tempPath() + QString("/skyhand-%1").arg(getuid());
    return runtime + "/skyhand";
}

QString Desktops::swayConfig(const QString &infoFile) {
    // Written to a temporary file and moved, so it's never read half done.
    return QString("# Written by Skyhand for an agent desktop.\n"
                   "default_border none\n"
                   "default_floating_border none\n"
                   "focus_follows_mouse no\n"
                   "exec sh -c 'printf \"%s\\n%s\\n\" \"$WAYLAND_DISPLAY\" \"$SWAYSOCK\" > \"%1\" && mv \"%1\" \"%2\"'\n")
        .arg(infoFile + ".tmp", infoFile);
}

bool Desktops::parseMonitors(const QByteArray &json, Screen *screen) {
    const QJsonArray monitors = QJsonDocument::fromJson(json).array();
    QRect layout;
    bool found = false;
    for (const QJsonValue &value : monitors) {
        const QJsonObject monitor = value.toObject();
        if (monitor.value("disabled").toBool())
            continue;
        const double scale = monitor.value("scale").toDouble(1);
        int width = int(std::lround(monitor.value("width").toInt() / scale));
        int height = int(std::lround(monitor.value("height").toInt() / scale));
        // A monitor turned on its side is as wide as it is tall.
        if (monitor.value("transform").toInt() % 2 == 1)
            std::swap(width, height);
        const QRect rect(monitor.value("x").toInt(), monitor.value("y").toInt(), width, height);
        layout = layout.united(rect);
        if (monitor.value("focused").toBool() || !found) {
            screen->geometry = rect;
            screen->output = monitor.value("name").toString();
            found = found || monitor.value("focused").toBool();
        }
    }
    screen->layout = layout;
    return !layout.isEmpty();
}

QRect Desktops::parseSwayOutputs(const QByteArray &json) {
    const QJsonArray outputs = QJsonDocument::fromJson(json).array();
    for (const QJsonValue &value : outputs) {
        const QJsonObject rect = value.toObject().value("rect").toObject();
        if (rect.value("width").toInt() > 0)
            return QRect(0, 0, rect.value("width").toInt(), rect.value("height").toInt());
    }
    return {};
}

void Desktops::prepare(const QString &workplace, const Ready &ready) {
    if (workplace == "screen")
        prepareHost(ready);
    else
        prepareAgentDesktop(ready);
}

void Desktops::run(const QString &program, const QStringList &arguments, const QHash<QString, QString> &env,
                   const std::function<void(int, const QByteArray &)> &done) {
    auto *process = new QProcess(this);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    for (auto it = env.begin(); it != env.end(); ++it)
        environment.insert(it.key(), it.value());
    process->setProcessEnvironment(environment);
    connect(process, &QProcess::finished, this, [process, done](int code) {
        done(code, process->readAllStandardOutput());
        process->deleteLater();
    });
    connect(process, &QProcess::errorOccurred, this, [process, done](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            done(-1, QByteArray());
            process->deleteLater();
        }
    });
    QTimer::singleShot(4000, process, &QProcess::kill);
    process->start(program, arguments);
}

void Desktops::prepareHost(const Ready &ready) {
    run(m_hyprctl, {"monitors", "-j"}, {}, [ready](int code, const QByteArray &out) {
        Screen screen;
        screen.display = qEnvironmentVariable("WAYLAND_DISPLAY");
        if (code != 0 || !parseMonitors(out, &screen))
            ready({}, "couldn't ask Hyprland for the monitors");
        else
            ready(screen, {});
    });
}

bool Desktops::readInfo(const QString &workspace, QString *display, QString *socket) const {
    QFile file(runtimeDirectory() + "/desktops/" + workspace + "/info");
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QStringList lines = QString::fromUtf8(file.readAll()).split('\n');
    *display = lines.value(0).trimmed();
    *socket = lines.value(1).trimmed();
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    // Alive while its Wayland socket is still there.
    return !display->isEmpty() && QFileInfo::exists(runtime + "/" + *display) && QFileInfo::exists(*socket);
}

void Desktops::prepareAgentDesktop(const Ready &ready) {
    // Windows on a hidden workspace get no frames, so a nested compositor on
    // one would stall; agent desktops keep drawing while out of sight.
    run(m_hyprctl,
        {"eval", "hl.window_rule({ name = \"skyhand-agent-desktops\", match = { class = \"^wlroots$\" }, "
                 "render_unfocused = true })"},
        {}, [](int, const QByteArray &) {});

    // The newest agent workspace with a desktop still running is reused.
    QString display, socket;
    const QStringList names = m_workspaces->names();
    for (auto it = names.crbegin(); it != names.crend(); ++it) {
        if (readInfo(*it, &display, &socket)) {
            waitForDesktop(*it, 1, ready);
            return;
        }
    }

    const QString workspace = m_workspaces->create();
    const QString directory = runtimeDirectory() + "/desktops/" + workspace;
    QDir(directory).removeRecursively();
    QDir().mkpath(directory);
    QFile config(directory + "/sway.conf");
    if (!config.open(QIODevice::WriteOnly)) {
        ready({}, config.errorString());
        return;
    }
    config.write(swayConfig(directory + "/info").toUtf8());
    config.close();

    // Launched by Hyprland straight onto the agent workspace, without
    // switching to it. Pixman keeps the nested sway off the GPU's toes.
    const QString command = QString("env WLR_BACKENDS=wayland WLR_RENDERER=pixman sway -c %1")
                                .arg(shellQuote(directory + "/sway.conf"));
    run(m_hyprctl,
        {"eval", QString("hl.exec_cmd(%1, { workspace = %2 })")
                     .arg(luaQuote(command), luaQuote("name:" + workspace + " silent"))},
        {}, [](int, const QByteArray &) {});
    waitForDesktop(workspace, 150, ready);
}

void Desktops::waitForDesktop(const QString &workspace, int attempts, const Ready &ready) {
    QString display, socket;
    if (!readInfo(workspace, &display, &socket)) {
        if (attempts <= 1) {
            ready({}, "the agent desktop didn't start (is sway installed?)");
            return;
        }
        QTimer::singleShot(100, this, [this, workspace, attempts, ready] { waitForDesktop(workspace, attempts - 1, ready); });
        return;
    }
    run("swaymsg", {"-s", socket, "-t", "get_outputs", "-r"}, {}, [=](int code, const QByteArray &out) {
        Screen screen;
        screen.display = display;
        screen.swaySocket = socket;
        screen.workspace = workspace;
        screen.geometry = parseSwayOutputs(out);
        screen.layout = screen.geometry;
        if (code != 0 || screen.geometry.isEmpty())
            ready({}, "couldn't measure the agent desktop");
        else
            ready(screen, {});
    });
}

void Desktops::stop(const QString &workspace) {
    QString display, socket;
    if (readInfo(workspace, &display, &socket))
        QProcess::startDetached("swaymsg", {"-s", socket, "exit"});
    QDir(runtimeDirectory() + "/desktops/" + workspace).removeRecursively();
}
