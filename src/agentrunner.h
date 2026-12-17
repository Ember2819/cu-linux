#pragma once

#include <QDateTime>
#include <QFile>
#include <QJsonObject>
#include <QList>
#include <QLocalServer>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QTemporaryFile>
#include <memory>

#include "computer.h"
#include "desktops.h"

class AgentCursor;
class AgentWorkspaces;
class ModelCatalog;
class QLocalSocket;
class Settings;

// One agent run: the prompt goes to Codex, OpenCode or Claude, which gets Skyhand's
// tools through `skyhand mcp` and works the screen with them until it's done.
class AgentRunner : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY pausedChanged)
    Q_PROPERTY(bool onScreen READ onScreen NOTIFY runningChanged)
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)
    // What it's doing now ("Clicking"), or empty.
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    // Its last word: what it did or found.
    Q_PROPERTY(QString answer READ answer NOTIFY answerChanged)
    // Why it couldn't run, or what went wrong, or empty.
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)
    // The agent workspace it's on, or empty on the user's own screen.
    Q_PROPERTY(QString workspace READ workspace NOTIFY workspaceChanged)
    // Whether the next prompt carries on the conversation, so the agent
    // remembers what came before.
    Q_PROPERTY(bool inConversation READ inConversation NOTIFY conversationChanged)

public:
    AgentRunner(Settings *settings, ModelCatalog *catalog, AgentWorkspaces *workspaces, AgentCursor *cursor,
                const QString &hyprctl = "hyprctl", QObject *parent = nullptr);
    ~AgentRunner() override;

    bool running() const { return m_running; }
    bool paused() const { return m_paused; }
    bool onScreen() const { return m_target == "screen"; }
    QString mode() const { return m_mode; }
    void setMode(const QString &mode);
    Q_INVOKABLE QString targetFor(const QString &prompt) const;
    QString status() const { return m_status; }
    QString answer() const { return m_answer; }
    QString problem() const { return m_problem; }
    QString workspace() const { return m_workspace; }
    bool inConversation() const { return !m_session.isEmpty(); }

    Q_INVOKABLE void start(const QString &prompt);
    Q_INVOKABLE void pause();
    Q_INVOKABLE void resume();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void focusWorkspace();
    Q_INVOKABLE void clear();
    // Forgets the conversation, so the next prompt starts a new one.
    Q_INVOKABLE void newConversation();
    // Forgets the conversation and clears the drawer.
    Q_INVOKABLE void startOver();

    Desktops *desktops() { return &m_desktops; }

    static QString controlSocket();
    // Where the prompt says to work, or the default: "screen" when it talks
    // about the user's own screen or what's open on it, "agent-workspace"
    // when it asks for a workspace of its own.
    static QString inferWorkplace(const QString &prompt, const QString &fallback);
    // What the agent is told about its job, before the user's prompt.
    static QString instructions(const QString &prompt, bool agentDesktop);
    // A later prompt in the same conversation; `moved` when it now works
    // somewhere else than last time.
    static QString followUp(const QString &prompt, bool agentDesktop, bool moved);
    // The MCP servers in Codex's config.toml, which are turned off for a run
    // so it has only Skyhand's tools.
    static QStringList codexMcpServers(const QByteArray &configToml);
    static QStringList codexArguments(const QString &model, const QString &skyhand, const QString &token,
                                      const QStringList &otherServers, const QString &session = {}, bool guide = false);
    static QStringList opencodeArguments(const QString &model, const QString &session = {});
    // The MCP servers in OpenCode's config, turned off for a run likewise.
    static QStringList opencodeMcpServers(const QByteArray &configJsonc);
    static QByteArray opencodeConfig(const QString &skyhand, const QString &token, const QStringList &otherServers = {}, bool guide = false);
    static QStringList claudeArguments(const QString &model, const QByteArray &mcpConfig, const QString &session = {});
    // Only Skyhand's server, passed with --strict-mcp-config.
    static QByteArray claudeMcpConfig(const QString &skyhand, const QString &token, bool guide = false);
    // Reads one line of the CLI's JSON output: a final answer, or an error.
    struct Event {
        QString answer;
        QString error;
        // The conversation's id, to resume it with the next prompt.
        QString session;
    };
    static Event parseEvent(const QString &backend, const QByteArray &line);

    // A tool call from `skyhand mcp`; public so tests can make one directly.
    void request(const QJsonObject &message, const Computer::Done &done);

signals:
    void runningChanged();
    void pausedChanged();
    void modeChanged();
    void statusChanged();
    void answerChanged();
    void problemChanged();
    void workspaceChanged();
    void conversationChanged();

private:
    void prepare();
    void launch(const Screen &screen);
    void captureInitialFrame(const Screen &screen);
    void runCli(const Screen &screen, const QString &frame);
    void consumeOutput(bool final);
    void cancelTurn();
    void finish(const QString &problem);
    void setStatus(const QString &status);
    void setProblem(const QString &problem);
    void setAnswer(const QString &answer);
    void setWorkspace(const QString &workspace);
    void accept();
    void serveNext();
    bool listen();

    Settings *m_settings;
    ModelCatalog *m_catalog;
    AgentWorkspaces *m_workspaces;
    AgentCursor *m_cursor;
    Desktops m_desktops;
    Computer m_computer;
    std::unique_ptr<CursorView> m_view;
    QLocalServer m_server;
    QPointer<QProcess> m_process;
    QString m_mode;
    QString m_target;
    QString m_prompt;
    QString m_model;
    bool m_paused = false;
    bool m_preparing = false;
    bool m_interrupted = false;
    std::unique_ptr<QTemporaryFile> m_frame;
    QString m_backend;
    QString m_token;
    QByteArray m_stdout;
    QByteArray m_stderr;
    QString m_lastError;
    // What the CLI printed in the last run, for when something goes wrong.
    QFile m_log;
    bool m_running = false;
    // Bumped by every start and stop, so callbacks for an old run do nothing.
    int m_generation = 0;
    QString m_status;
    QString m_answer;
    QString m_problem;
    QString m_workspace;
    // The conversation: the CLI's id for it, what it was started with, where
    // it last worked, and when it last did.
    QString m_session;
    QString m_conversationKey;
    QString m_conversationWhere;
    QDateTime m_lastActive;

    struct Pending {
        QJsonObject message;
        Computer::Done done;
    };
    // Tool calls run one at a time: one pointer, one keyboard.
    QList<Pending> m_queue;
    Computer::Done m_pending;
    QJsonObject m_previousAction;
    int m_repeats = 0;
};
