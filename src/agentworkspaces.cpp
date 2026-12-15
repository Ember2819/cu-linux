#include "agentworkspaces.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>

namespace {

const QString prefix = "agent-";

} // namespace

AgentWorkspaces::AgentWorkspaces(const QString &stateFile, const QString &hyprctl, const QString &hyprlandEvents,
                                 QObject *parent)
    : QObject(parent), m_stateFile(stateFile), m_hyprctl(hyprctl), m_eventsPath(hyprlandEvents) {
    load();
    // Workspaces made by an earlier run are held open again.
    reapply();

    m_reconnect.setSingleShot(true);
    m_reconnect.setInterval(2000);
    connect(&m_reconnect, &QTimer::timeout, this, &AgentWorkspaces::connectEvents);
    connect(&m_events, &QLocalSocket::readyRead, this, [this] {
        m_eventBuffer += m_events.readAll();
        qsizetype end;
        while ((end = m_eventBuffer.indexOf('\n')) >= 0) {
            const QByteArray line = m_eventBuffer.left(end);
            m_eventBuffer.remove(0, end + 1);
            if (line.startsWith("configreloaded>>"))
                reapply();
        }
    });
    connect(&m_events, &QLocalSocket::disconnected, &m_reconnect, qOverload<>(&QTimer::start));
    connect(&m_events, &QLocalSocket::errorOccurred, &m_reconnect, qOverload<>(&QTimer::start));
    connectEvents();
}

QString AgentWorkspaces::defaultStateFile() {
    QString state = qEnvironmentVariable("XDG_STATE_HOME");
    if (state.isEmpty())
        state = QDir::homePath() + "/.local/state";
    return state + "/skyhand/agent-workspaces.json";
}

QString AgentWorkspaces::defaultEventSocket() {
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    const QString signature = qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE");
    if (runtime.isEmpty() || signature.isEmpty())
        return {};
    return runtime + "/hypr/" + signature + "/.socket2.sock";
}

bool AgentWorkspaces::validName(const QString &name) {
    // Names go into Lua and the bar's shell commands, so only these.
    static const QRegularExpression pattern("^agent-[1-9][0-9]{0,3}$");
    return pattern.match(name).hasMatch();
}

void AgentWorkspaces::connectEvents() {
    if (m_eventsPath.isEmpty() || m_events.state() != QLocalSocket::UnconnectedState)
        return;
    m_eventBuffer.clear();
    m_events.connectToServer(m_eventsPath);
}

QString AgentWorkspaces::create() {
    int number = 1;
    while (m_names.contains(prefix + QString::number(number)))
        ++number;
    const QString name = prefix + QString::number(number);
    m_names << name;
    save();
    emit namesChanged();
    hold(name, true);
    return name;
}

void AgentWorkspaces::close(const QString &name) {
    if (!m_names.removeOne(name))
        return;
    save();
    emit namesChanged();
    emit closed(name);
    // Not persistent any more, Hyprland drops it once it's empty and not shown.
    hold(name, false);
}

void AgentWorkspaces::focus(const QString &name) {
    if (!validName(name))
        return;
    run({"dispatch", QString("hl.dsp.focus({ workspace = \"name:%1\" })").arg(name)});
}

bool AgentWorkspaces::handleCommand(const QStringList &words) {
    const QString action = words.value(0);
    if (action == "new" && words.size() == 1)
        create();
    else if (action == "close" && words.size() == 2 && validName(words[1]))
        close(words[1]);
    else if (action == "focus" && words.size() == 2 && validName(words[1]))
        focus(words[1]);
    else
        return false;
    return true;
}

void AgentWorkspaces::reapply() {
    for (const QString &name : std::as_const(m_names))
        hold(name, true);
}

void AgentWorkspaces::hold(const QString &name, bool persistent) {
    run({"eval", QString("hl.workspace_rule({ workspace = \"name:%1\", persistent = %2 })")
                     .arg(name, persistent ? "true" : "false")});
}

void AgentWorkspaces::run(const QStringList &arguments) {
    if (m_hyprctl.isEmpty())
        return;
    auto *process = new QProcess(this);
    process->setProgram(m_hyprctl);
    process->setArguments(arguments);
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            setProblem(process->program() + ": " + process->errorString());
            process->deleteLater();
        }
    });
    connect(process, &QProcess::finished, this, [this, process](int code) {
        const QString out = QString::fromUtf8(process->readAll()).trimmed();
        // hyprctl answers "ok", and says what's wrong on stdout otherwise.
        if (code != 0 || (!out.isEmpty() && out != "ok"))
            setProblem(out.isEmpty() ? QString("hyprctl exited with %1").arg(code) : out.section('\n', 0, 0));
        else
            setProblem({});
        process->deleteLater();
    });
    process->setProcessChannelMode(QProcess::MergedChannels);
    process->start();
}

void AgentWorkspaces::load() {
    QFile file(m_stateFile);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonArray list = QJsonDocument::fromJson(file.readAll()).object().value("workspaces").toArray();
    for (const QJsonValue &value : list) {
        const QString name = value.toObject().value("name").toString();
        if (validName(name) && !m_names.contains(name))
            m_names << name;
    }
}

void AgentWorkspaces::save() {
    QDir().mkpath(QFileInfo(m_stateFile).absolutePath());
    QJsonArray list;
    for (const QString &name : std::as_const(m_names))
        list << QJsonObject{{"name", name}, {"number", name.mid(prefix.size()).toInt()}};
    QSaveFile file(m_stateFile);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        setProblem(file.errorString());
        return;
    }
    file.write(QJsonDocument(QJsonObject{{"workspaces", list}}).toJson());
    if (!file.commit())
        setProblem(file.errorString());
}

void AgentWorkspaces::setProblem(const QString &problem) {
    if (m_problem == problem)
        return;
    m_problem = problem;
    emit problemChanged();
}

AgentWorkspaces::~AgentWorkspaces() {
    // Quitting mid-call, give what was asked of the system a moment to finish
    // rather than kill it halfway.
    for (QProcess *process : findChildren<QProcess *>())
        process->waitForFinished(500);
}
