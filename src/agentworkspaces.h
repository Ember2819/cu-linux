#pragma once

#include <QLocalSocket>
#include <QObject>
#include <QStringList>
#include <QTimer>

// Workspaces that belong to agents, so they can work while the user keeps
// working in their own. Each is a Hyprland named workspace (agent-1, agent-2,
// ...) held open by a persistent workspace rule even while it's empty.
//
// The list lives in a state file the Skyhand bar widget reads to show them in
// blue beside the user's own workspaces. A Hyprland config reload drops rules
// added at run time, so the rules go back in whenever Hyprland says it reloaded.
class AgentWorkspaces : public QObject {
    Q_OBJECT
    Q_PROPERTY(QStringList names READ names NOTIFY namesChanged)
    // What went wrong talking to Hyprland, in its words, or empty.
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)

public:
    // Tests pass a temp state file, a fake hyprctl, and their own event socket.
    explicit AgentWorkspaces(const QString &stateFile = defaultStateFile(), const QString &hyprctl = "hyprctl",
                             const QString &hyprlandEvents = defaultEventSocket(), QObject *parent = nullptr);
    ~AgentWorkspaces() override;

    static QString defaultStateFile();
    static QString defaultEventSocket();
    static bool validName(const QString &name);

    QStringList names() const { return m_names; }
    QString problem() const { return m_problem; }

    // Makes the next agent-N workspace, without switching to it, and returns
    // its name.
    Q_INVOKABLE QString create();
    Q_INVOKABLE void close(const QString &name);
    Q_INVOKABLE void focus(const QString &name);

    // A command from the command line: new, close <name> or focus <name>.
    bool handleCommand(const QStringList &words);

signals:
    void namesChanged();
    void problemChanged();
    // An agent workspace was closed, so whatever ran on it should end.
    void closed(const QString &name);

private:
    void load();
    void save();
    void reapply();
    void hold(const QString &name, bool persistent);
    void run(const QStringList &arguments);
    void setProblem(const QString &problem);
    void connectEvents();

    QString m_stateFile;
    QString m_hyprctl;
    QString m_eventsPath;
    QStringList m_names;
    QString m_problem;
    QLocalSocket m_events;
    QByteArray m_eventBuffer;
    QTimer m_reconnect;
};
