#include "agentrunner.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QProcessEnvironment>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTimer>

#include "agentcursor.h"
#include "agentworkspaces.h"
#include "modelcatalog.h"
#include "settings.h"

#include <QDateTime>

namespace {

// The overlay on the user's screen draws in that monitor's own coordinates.
class HostCursorView : public CursorView {
public:
    HostCursorView(AgentCursor *cursor, const QPoint &origin) : m_cursor(cursor), m_origin(origin) {}
    void show(const QPointF &at) override { m_cursor->showAt(at.x() - m_origin.x(), at.y() - m_origin.y()); }
    void move(const QPointF &to) override { m_cursor->moveTo(to.x() - m_origin.x(), to.y() - m_origin.y()); }
    void click() override { m_cursor->click(); }
    void hide() override { m_cursor->hide(); }

private:
    QPointer<AgentCursor> m_cursor;
    QPoint m_origin;
};

// An agent desktop gets its cursor from `skyhand cursor-host`, running on the
// desktop's own display and told where to point on its stdin. Moves are sent
// at most once a frame.
class NestedCursorView : public CursorView {
public:
    explicit NestedCursorView(const QString &display) {
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert("WAYLAND_DISPLAY", display);
        environment.insert("QT_QPA_PLATFORM", "wayland");
        environment.remove("DISPLAY");
        m_process.setProcessEnvironment(environment);
        m_process.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        m_process.start(QCoreApplication::applicationFilePath(), {"cursor-host"});
    }
    ~NestedCursorView() override {
        m_process.closeWriteChannel();
        if (!m_process.waitForFinished(500))
            m_process.kill();
        m_process.waitForFinished(200);
    }
    void show(const QPointF &at) override { send(QString("show %1 %2").arg(at.x()).arg(at.y())); }
    void move(const QPointF &to) override { send(QString("move %1 %2").arg(to.x()).arg(to.y())); }
    void click() override { send("click"); }
    void hide() override { send("hide"); }

private:
    void send(const QString &line) {
        if (m_process.state() != QProcess::NotRunning)
            m_process.write(line.toUtf8() + '\n');
    }
    QProcess m_process;
};

QString tomlString(const QString &text) {
    QString quoted = text;
    quoted.replace('\\', "\\\\").replace('"', "\\\"");
    return '"' + quoted + '"';
}

QString lastLine(const QByteArray &text) {
    const QStringList lines = QString::fromUtf8(text).split('\n', Qt::SkipEmptyParts);
    for (auto it = lines.crbegin(); it != lines.crend(); ++it)
        if (!it->trimmed().isEmpty())
            return it->trimmed().left(300);
    return {};
}

QString stateDirectory() {
    QString state = qEnvironmentVariable("XDG_STATE_HOME");
    if (state.isEmpty())
        state = QDir::homePath() + "/.local/state";
    return state + "/skyhand";
}

} // namespace

AgentRunner::AgentRunner(Settings *settings, ModelCatalog *catalog, AgentWorkspaces *workspaces, AgentCursor *cursor,
                         const QString &hyprctl, QObject *parent)
    : QObject(parent), m_settings(settings), m_catalog(catalog), m_workspaces(workspaces), m_cursor(cursor),
      m_desktops(workspaces, hyprctl) {
    connect(&m_computer, &Computer::acting, this, [this](const QString &description) { setStatus(description); });
    connect(&m_server, &QLocalServer::newConnection, this, &AgentRunner::accept);
}

AgentRunner::~AgentRunner() {
    ++m_generation;
    if (m_process) {
        m_process->disconnect(this);
        m_process->kill();
        m_process->waitForFinished(1000);
    }
    m_computer.end();
    m_view.reset();
}

QString AgentRunner::controlSocket() { return Desktops::runtimeDirectory() + "/control.sock"; }

QString AgentRunner::inferWorkplace(const QString &prompt, const QString &fallback) {
    const QString text = prompt.toLower();
    static const QRegularExpression ownWorkspace(
        R"(\b(agent workspace|own workspace|new workspace|separate workspace|other workspace|in the background|while i work|don'?t touch my|without (touching|using) my)\b)");
    static const QRegularExpression userScreen(
        R"(\b(my screen|my desktop|this screen|on screen|the screen i|this window|this page|this tab|this app|current (window|page|tab|app)|what i'?m (looking at|doing)|in front of me|my (open|current) )\b)");
    if (ownWorkspace.match(text).hasMatch())
        return "agent-workspace";
    if (userScreen.match(text).hasMatch())
        return "screen";
    return fallback;
}

namespace {

QString whereText(bool agentDesktop) {
    return agentDesktop
               ? QStringLiteral("You are on a desktop of your own: open what you need with launch_app. The user keeps "
                                "working on their own screen meanwhile and can't be disturbed by you.")
               : QStringLiteral("You are on the user's own screen, with their windows on it, and they may be watching. "
                                "Leave their other windows alone unless the task is about them. The Skyhand pill and "
                                "its drawer on the right edge are you: don't click them.");
}

} // namespace

QString AgentRunner::instructions(const QString &prompt, bool agentDesktop) {
    return QString(
               "You are Skyhand, an agent using a Linux computer (Hyprland) for its user. %1\n\n"
               "You see and use the computer only through Skyhand's tools: screenshot, move_mouse, left_click, "
               "right_click, drag, type and launch_app. Coordinates are pixels in the latest screenshot. Every "
               "action answers with a fresh screenshot, so look at it before the next step, and only call "
               "screenshot when you need to look without acting.\n\n"
               "Aim precisely. Screenshots have faint lines every 100 pixels, numbered along the top and left "
               "edges: find the numbered lines nearest your target and measure from them, and aim at the middle "
               "of what you click. After every click, check in the new screenshot that it hit what you meant "
               "(Skyhand's white pointer shows where it clicked, and the text says where the pointer is); if it "
               "didn't, put it right before going on. Where the keyboard works (a calculator, a search box, a "
               "form field), typing is surer than clicking many small buttons, unless the user asks for clicks.\n\n"
               "Take the most direct route. Click a field before typing into it; put a newline in the text to "
               "press Enter. Don't run shell commands or edit files: everything happens on the screen.\n\n"
               "Stop and say so instead of finishing anything that spends money, sends a message or post for "
               "the user, deletes their things, or enters a password. When you're done, reply with one or two "
               "plain sentences saying what you did or found. The user may follow up with more requests in this "
               "same conversation.\n\n"
               "The user asks:\n%2")
        .arg(whereText(agentDesktop), prompt);
}

QString AgentRunner::followUp(const QString &prompt, bool agentDesktop, bool moved) {
    // The screen may have changed since the last request, so the agent
    // looks again before acting.
    return QString("%1The user asks next (take a fresh screenshot first; the screen may have changed):\n%2")
        .arg(moved ? whereText(agentDesktop) + "\n\n" : QString(), prompt);
}

QStringList AgentRunner::codexMcpServers(const QByteArray &configToml) {
    QStringList names;
    static const QRegularExpression table(R"(^\s*\[mcp_servers\.("?)([^\]."]+)\1\]\s*$)");
    for (const QByteArray &raw : configToml.split('\n')) {
        const auto match = table.match(QString::fromUtf8(raw));
        if (match.hasMatch() && !names.contains(match.captured(2)))
            names << match.captured(2);
    }
    names.removeAll("skyhand");
    return names;
}

QStringList AgentRunner::codexArguments(const QString &model, const QString &skyhand, const QString &token,
                                        const QStringList &otherServers, const QString &session) {
    // A follow-up resumes the conversation, so the agent remembers what it
    // was asked and did before.
    QStringList arguments{"exec"};
    if (!session.isEmpty())
        arguments << "resume";
    arguments << "--json" << "--skip-git-repo-check";
    // Read-only: the agent's own shell can look but not change anything.
    arguments << "-c" << "sandbox_mode=\"read-only\"";
    if (!model.isEmpty())
        arguments << "-m" << model;
    arguments << "-c" << "mcp_servers.skyhand.command=" + tomlString(skyhand);
    arguments << "-c"
              << QString("mcp_servers.skyhand.args=[%1, %2, %3, %4, %5]")
                     .arg(tomlString("mcp"), tomlString("--run"), tomlString(token), tomlString("--socket"),
                          tomlString(controlSocket()));
    arguments << "-c" << "mcp_servers.skyhand.tool_timeout_sec=120";
    arguments << "-c" << "mcp_servers.skyhand.startup_timeout_sec=20";
    arguments << "-c" << "mcp_servers.skyhand.enabled=true";
    // Run headless, Codex can't ask whether a tool may run, so it refuses
    // any that needs asking. Skyhand's tools are the whole point of the run.
    arguments << "-c" << "mcp_servers.skyhand.default_tools_approval_mode=\"approve\"";
    for (const QString &name : otherServers)
        arguments << "-c" << QString("mcp_servers.%1.enabled=false").arg(name);
    if (!session.isEmpty())
        arguments << session;
    // The prompt comes on stdin.
    arguments << "-";
    return arguments;
}

QStringList AgentRunner::opencodeArguments(const QString &model, const QString &session) {
    QStringList arguments{"run", "--format", "json", "--auto", "--standalone"};
    if (!model.isEmpty())
        arguments << "-m" << model;
    if (!session.isEmpty())
        arguments << "--session" << session;
    return arguments;
}

QStringList AgentRunner::opencodeMcpServers(const QByteArray &configJsonc) {
    const QJsonObject mcp =
        QJsonDocument::fromJson(ModelCatalog::stripComments(configJsonc)).object().value("mcp").toObject();
    // OpenCode 2 keeps them under mcp.servers; older configs right in mcp.
    const QJsonObject servers = mcp.value("servers").isObject() ? mcp.value("servers").toObject() : mcp;
    QStringList names;
    for (auto it = servers.begin(); it != servers.end(); ++it)
        if (it.value().isObject() && it.key() != "skyhand")
            names << it.key();
    return names;
}

QByteArray AgentRunner::opencodeConfig(const QString &skyhand, const QString &token, const QStringList &otherServers) {
    QJsonObject servers{{"skyhand", QJsonObject{{"type", "local"},
                                                {"command", QJsonArray{skyhand, "mcp", "--run", token, "--socket",
                                                                       controlSocket()}},
                                                {"enabled", true},
                                                {"timeout", 120000}}}};
    // Only Skyhand's tools: another server's screenshot tool would only
    // confuse which screen is which.
    for (const QString &name : otherServers)
        servers.insert(name, QJsonObject{{"enabled", false}});
    const QJsonObject config{
        {"mcp", QJsonObject{{"servers", servers}}},
        // Everything happens on the screen; --auto approves only what isn't
        // denied here.
        {"permission", QJsonObject{{"bash", "deny"}, {"edit", "deny"}, {"webfetch", "deny"}}},
    };
    return QJsonDocument(config).toJson(QJsonDocument::Compact);
}

QStringList AgentRunner::claudeArguments(const QString &model, const QByteArray &mcpConfig, const QString &session) {
    // --tools, --mcp-config and --allowedTools take any number of values, so
    // each is followed by another option, never by a bare value that would
    // be swallowed. The prompt comes on stdin.
    QStringList arguments{"-p", "--output-format", "stream-json", "--verbose"};
    // No built-in tools (Bash, Edit, WebFetch): everything happens on the screen.
    arguments << "--tools" << "";
    // Only Skyhand's server, not the user's others.
    arguments << "--strict-mcp-config" << "--mcp-config" << QString::fromUtf8(mcpConfig);
    // Run headless, Claude can't ask whether a tool may run, so anything not
    // allowed here is denied. Skyhand's tools are the whole point of the run.
    arguments << "--allowedTools" << "mcp__skyhand" << "--permission-mode" << "dontAsk";
    if (!model.isEmpty())
        arguments << "--model" << model;
    if (!session.isEmpty())
        arguments << "--resume" << session;
    return arguments;
}

QByteArray AgentRunner::claudeMcpConfig(const QString &skyhand, const QString &token) {
    const QJsonObject config{{"mcpServers",
                              QJsonObject{{"skyhand", QJsonObject{{"type", "stdio"},
                                                                  {"command", skyhand},
                                                                  {"args", QJsonArray{"mcp", "--run", token, "--socket",
                                                                                      controlSocket()}}}}}}};
    return QJsonDocument(config).toJson(QJsonDocument::Compact);
}

AgentRunner::Event AgentRunner::parseEvent(const QString &backend, const QByteArray &line) {
    Event event;
    const QJsonObject object = QJsonDocument::fromJson(line).object();
    const QString type = object.value("type").toString();
    if (backend == "codex") {
        const QJsonObject item = object.value("item").toObject();
        if (type == "thread.started")
            event.session = object.value("thread_id").toString();
        else if (type == "item.completed" && item.value("type").toString() == "agent_message")
            event.answer = item.value("text").toString().trimmed();
        else if (type == "turn.failed")
            event.error = object.value("error").toObject().value("message").toString();
        else if (type == "error")
            event.error = object.value("message").toString();
    } else if (backend == "claude") {
        if (type == "system" && object.value("subtype").toString() == "init") {
            event.session = object.value("session_id").toString();
        } else if (type == "assistant") {
            // Text between tool calls shows as the latest word.
            QStringList texts;
            for (const QJsonValue &block : object.value("message").toObject().value("content").toArray())
                if (block.toObject().value("type").toString() == "text")
                    texts << block.toObject().value("text").toString();
            event.answer = texts.join("").trimmed();
        } else if (type == "result") {
            event.session = object.value("session_id").toString();
            if (!object.value("is_error").toBool()) {
                event.answer = object.value("result").toString().trimmed();
            } else {
                event.error = object.value("result").toString().trimmed();
                if (event.error.isEmpty()) {
                    QStringList errors;
                    for (const QJsonValue &error : object.value("errors").toArray())
                        errors << error.toString();
                    event.error = errors.join("\n");
                }
                if (event.error.isEmpty())
                    event.error = object.value("subtype").toString();
            }
        }
    } else {
        const QJsonObject part = object.value("part").toObject();
        event.session = object.value("sessionID").toString();
        if (event.session.isEmpty())
            event.session = part.value("sessionID").toString();
        if (type == "text")
            event.answer = part.value("text").toString().trimmed();
        else if (type == "error") {
            const QJsonObject error = object.value("error").toObject();
            event.error = error.value("data").toObject().value("message").toString();
            if (event.error.isEmpty())
                event.error = error.value("message").toString();
            if (event.error.isEmpty())
                event.error = error.value("name").toString();
        }
    }
    return event;
}

void AgentRunner::start(const QString &prompt) {
    const QString text = prompt.trimmed();
    if (text.isEmpty() || m_running)
        return;
    m_backend = m_settings->backend();
    const QString model = m_settings->model();
    setAnswer({});
    setProblem({});

    // Skyhand works from screenshots: a model that can't see would be blind.
    const QString vision = m_catalog->vision(m_backend, model);
    const QString resolved = m_catalog->resolvedModel(m_backend, model);
    // Codex with nothing picked runs its own default, one of OpenAI's current
    // models, all of which see.
    const bool codexDefault = m_backend == "codex" && resolved.isEmpty();
    if (vision == "no") {
        setProblem(tr("%1 can't see images, and Skyhand works from screenshots. Pick a model with vision in settings.")
                       .arg(resolved));
        return;
    }
    if (vision == "unknown" && !codexDefault && m_catalog->revision() > 0) {
        setProblem(resolved.isEmpty()
                       ? tr("Pick a model with vision in settings first.")
                       : tr("Skyhand can't tell whether %1 can see images. Pick a model with vision in settings.")
                             .arg(resolved));
        return;
    }

    // A conversation goes on while the agent and model stay the same and
    // the user comes back within half an hour; otherwise it starts afresh.
    const QString key = m_backend + "|" + model;
    if (key != m_conversationKey || !m_lastActive.isValid() || m_lastActive.secsTo(QDateTime::currentDateTime()) > 30 * 60)
        newConversation();
    m_conversationKey = key;

    m_running = true;
    emit runningChanged();
    const int generation = ++m_generation;
    const QString workplace = inferWorkplace(text, m_settings->workplace());
    setStatus(workplace == "screen" ? tr("Getting ready") : tr("Setting up an agent desktop"));
    m_desktops.prepare(workplace, [this, generation, text](const Screen &screen, const QString &error) {
        if (generation != m_generation)
            return;
        if (!error.isEmpty())
            finish(error);
        else
            launch(screen, text);
    });
}

bool AgentRunner::listen() {
    if (m_server.isListening())
        return true;
    QDir().mkpath(Desktops::runtimeDirectory());
    QLocalServer::removeServer(controlSocket());
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    return m_server.listen(controlSocket());
}

void AgentRunner::launch(const Screen &screen, const QString &prompt) {
    setWorkspace(screen.workspace);
    if (!listen()) {
        finish(tr("Skyhand couldn't open its control socket: %1").arg(m_server.errorString()));
        return;
    }
    if (screen.isAgentDesktop())
        m_view = std::make_unique<NestedCursorView>(screen.display);
    else
        m_view = std::make_unique<HostCursorView>(m_cursor, screen.geometry.topLeft());
    QString error;
    if (!m_computer.begin(screen, m_view.get(), &error)) {
        finish(error);
        return;
    }

    QByteArray random(16, 0);
    for (char &byte : random)
        byte = char(QRandomGenerator::system()->bounded(256));
    m_token = QString::fromLatin1(random.toHex());

    const QString skyhand = QCoreApplication::applicationFilePath();
    const QString workdir = stateDirectory() + "/agent";
    QDir().mkpath(workdir);
    const QString model = m_settings->model();
    const bool resuming = !m_session.isEmpty();
    const QString message = resuming ? followUp(prompt, screen.isAgentDesktop(), m_conversationWhere != screen.workspace)
                                     : instructions(prompt, screen.isAgentDesktop());
    m_conversationWhere = screen.workspace;

    m_log.close();
    m_log.setFileName(stateDirectory() + "/last-run.log");
    if (!m_log.open(QIODevice::WriteOnly | QIODevice::Truncate))
        qWarning("skyhand: can't write %s", qPrintable(m_log.fileName()));
    m_log.write(QString("%1 on %2, model %3, %4\n")
                    .arg(m_backend, screen.isAgentDesktop() ? screen.workspace : "the screen",
                         model.isEmpty() ? "default" : model,
                         resuming ? "continuing " + m_session : "new conversation")
                    .toUtf8());
    m_log.write(message.toUtf8() + "\n---\n");

    auto *process = new QProcess(this);
    m_process = process;
    m_stdout.clear();
    m_stderr.clear();
    m_lastError.clear();
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    process->setWorkingDirectory(workdir);
    QString program;
    QStringList arguments;
    if (m_backend == "codex") {
        QString codexHome = qEnvironmentVariable("CODEX_HOME");
        if (codexHome.isEmpty())
            codexHome = QDir::homePath() + "/.codex";
        QFile config(codexHome + "/config.toml");
        const QByteArray toml = config.open(QIODevice::ReadOnly) ? config.readAll() : QByteArray();
        program = "codex";
        arguments = codexArguments(model, skyhand, m_token, codexMcpServers(toml), m_session);
    } else if (m_backend == "claude") {
        program = "claude";
        arguments = claudeArguments(model, claudeMcpConfig(skyhand, m_token), m_session);
    } else {
        program = "opencode";
        arguments = opencodeArguments(model, m_session);
        arguments << message;
        QByteArray userConfig;
        for (const char *name : {"opencode.json", "opencode.jsonc", "config.json"}) {
            QFile file(QDir::homePath() + "/.config/opencode/" + QString::fromLatin1(name));
            if (file.open(QIODevice::ReadOnly)) {
                userConfig = file.readAll();
                break;
            }
        }
        environment.insert("OPENCODE_CONFIG_CONTENT",
                           QString::fromUtf8(opencodeConfig(skyhand, m_token, opencodeMcpServers(userConfig))));
    }
    process->setProcessEnvironment(environment);

    const int generation = m_generation;
    connect(process, &QProcess::readyReadStandardOutput, this, [this, process, generation] {
        if (generation != m_generation)
            return;
        const QByteArray out = process->readAllStandardOutput();
        m_log.write(out);
        m_log.flush();
        m_stdout += out;
        qsizetype newline;
        while ((newline = m_stdout.indexOf('\n')) >= 0) {
            const QByteArray line = m_stdout.left(newline);
            m_stdout.remove(0, newline + 1);
            const Event event = parseEvent(m_backend, line);
            if (!event.session.isEmpty() && event.session != m_session) {
                m_session = event.session;
                emit conversationChanged();
            }
            if (!event.answer.isEmpty())
                setAnswer(event.answer);
            if (!event.error.isEmpty())
                m_lastError = event.error;
        }
    });
    connect(process, &QProcess::readyReadStandardError, this, [this, process] {
        const QByteArray err = process->readAllStandardError();
        m_stderr = (m_stderr + err).right(4000);
        m_log.write(err);
        m_log.flush();
    });
    connect(process, &QProcess::errorOccurred, this, [this, process, generation, program](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart || generation != m_generation)
            return;
        process->deleteLater();
        finish(tr("%1 isn't installed, or isn't on PATH.").arg(program));
    });
    connect(process, &QProcess::finished, this, [this, process, generation](int code, QProcess::ExitStatus status) {
        process->deleteLater();
        if (generation != m_generation)
            return;
        QString problem;
        if (status != QProcess::NormalExit || code != 0) {
            problem = m_lastError;
            if (problem.isEmpty())
                problem = lastLine(m_stderr);
            if (problem.isEmpty())
                problem = tr("The agent stopped with an error.");
        }
        finish(m_answer.isEmpty() ? problem : QString());
    });
    setStatus(screen.isAgentDesktop() ? tr("Working in %1").arg(screen.workspace) : tr("Thinking"));
    process->start(program, arguments);
    if (m_backend == "codex" || m_backend == "claude") {
        process->write(message.toUtf8());
        process->closeWriteChannel();
    }
}

void AgentRunner::stop() {
    if (!m_running)
        return;
    if (m_process) {
        m_process->disconnect(this);
        m_process->terminate();
        QPointer<QProcess> process = m_process;
        QTimer::singleShot(2000, process, [process] {
            if (process)
                process->kill();
        });
        connect(process, &QProcess::finished, process, &QObject::deleteLater);
    }
    finish({});
    setStatus({});
}

void AgentRunner::finish(const QString &problem) {
    ++m_generation;
    m_lastActive = QDateTime::currentDateTime();
    m_process = nullptr;
    // Calls still waiting get told the run is over.
    const QList<Pending> queue = m_queue;
    m_queue.clear();
    m_busy = false;
    for (const Pending &pending : queue)
        pending.done(toolText("The run was stopped.", true));
    m_computer.end();
    m_view.reset();
    m_token.clear();
    setProblem(problem);
    setStatus({});
    if (m_running) {
        m_running = false;
        emit runningChanged();
    }
}

void AgentRunner::clear() {
    if (m_running)
        return;
    setAnswer({});
    setProblem({});
}

void AgentRunner::newConversation() {
    if (m_running)
        return;
    m_conversationWhere.clear();
    if (m_session.isEmpty())
        return;
    m_session.clear();
    emit conversationChanged();
}

void AgentRunner::startOver() {
    if (m_running)
        return;
    newConversation();
    clear();
}

void AgentRunner::focusWorkspace() {
    if (!m_workspace.isEmpty())
        m_workspaces->focus(m_workspace);
}

void AgentRunner::accept() {
    while (QLocalSocket *socket = m_server.nextPendingConnection()) {
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        auto buffer = std::make_shared<QByteArray>();
        connect(socket, &QLocalSocket::readyRead, this, [this, socket, buffer] {
            buffer->append(socket->readAll());
            if (buffer->size() > 1 << 20) {
                socket->abort();
                return;
            }
            const qsizetype newline = buffer->indexOf('\n');
            if (newline < 0)
                return;
            const QJsonObject message = QJsonDocument::fromJson(buffer->left(newline)).object();
            buffer->clear();
            QPointer<QLocalSocket> guard = socket;
            request(message, [guard](const QJsonObject &result) {
                if (!guard)
                    return;
                guard->write(QJsonDocument(result).toJson(QJsonDocument::Compact) + '\n');
                guard->flush();
                guard->disconnectFromServer();
            });
        });
    }
}

void AgentRunner::request(const QJsonObject &message, const Computer::Done &done) {
    // Only the agent this run started may use the computer.
    if (!m_running || m_token.isEmpty() || message.value("token").toString() != m_token) {
        done(toolText("That Skyhand run is over.", true));
        return;
    }
    m_queue << Pending{message, done};
    serveNext();
}

void AgentRunner::serveNext() {
    if (m_busy || m_queue.isEmpty())
        return;
    const Pending pending = m_queue.takeFirst();
    m_busy = true;
    const int generation = m_generation;
    m_computer.call(pending.message.value("tool").toString(), pending.message.value("arguments").toObject(),
                    [this, generation, pending](const QJsonObject &result) {
                        pending.done(result);
                        if (generation != m_generation)
                            return;
                        m_busy = false;
                        serveNext();
                    });
}

void AgentRunner::setStatus(const QString &status) {
    if (status == m_status)
        return;
    m_status = status;
    emit statusChanged();
}

void AgentRunner::setProblem(const QString &problem) {
    if (problem == m_problem)
        return;
    m_problem = problem;
    emit problemChanged();
}

void AgentRunner::setAnswer(const QString &answer) {
    if (answer == m_answer)
        return;
    m_answer = answer;
    emit answerChanged();
}

void AgentRunner::setWorkspace(const QString &workspace) {
    if (workspace == m_workspace)
        return;
    m_workspace = workspace;
    emit workspaceChanged();
}
