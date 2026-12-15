#pragma once

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QRect>
#include <QString>
#include <functional>

class AgentWorkspaces;

// Where an agent run works: a screen it sees in screenshots and points at.
struct Screen {
    // The Wayland display its input, screenshots and apps go to.
    QString display;
    // The screen the agent sees, in that display's global logical coordinates.
    QRect geometry;
    // The bounding box of every output there, which absolute pointer motion
    // is measured against.
    QRect layout;
    // grim's -o: the monitor on the user's screen; empty for an agent desktop,
    // which has only one.
    QString output;
    // The agent workspace holding it, empty for the user's own screen.
    QString workspace;
    // The nested sway's IPC socket, for an agent desktop.
    QString swaySocket;

    bool isAgentDesktop() const { return !workspace.isEmpty(); }
};

// Gets a Screen ready for a run. The user's own is the focused monitor. An
// agent desktop is a nested sway in a window on an agent workspace: its own
// display, pointer and keyboard, so the agent works there while the user keeps
// working, and anyone who switches to the workspace can watch.
class Desktops : public QObject {
    Q_OBJECT

public:
    using Ready = std::function<void(const Screen &screen, const QString &error)>;

    explicit Desktops(AgentWorkspaces *workspaces, const QString &hyprctl = "hyprctl", QObject *parent = nullptr);

    // "screen" or "agent-workspace".
    void prepare(const QString &workplace, const Ready &ready);
    // Ends the agent desktop on a workspace, if there is one.
    void stop(const QString &workspace);

    static QString runtimeDirectory();
    // The nested sway's config, which reports its display and IPC socket to
    // `info` once it's up.
    static QString swayConfig(const QString &infoFile);
    // The user's focused monitor, and the box around all of them, from
    // `hyprctl monitors -j`.
    static bool parseMonitors(const QByteArray &json, Screen *screen);
    // The first output's size, from `swaymsg -t get_outputs`.
    static QRect parseSwayOutputs(const QByteArray &json);

private:
    void prepareHost(const Ready &ready);
    void prepareAgentDesktop(const Ready &ready);
    void waitForDesktop(const QString &workspace, int attempts, const Ready &ready);
    bool readInfo(const QString &workspace, QString *display, QString *socket) const;
    void run(const QString &program, const QStringList &arguments, const QHash<QString, QString> &env,
             const std::function<void(int code, const QByteArray &out)> &done);

    AgentWorkspaces *m_workspaces;
    QString m_hyprctl;
};
