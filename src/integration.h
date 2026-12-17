#pragma once

#include <QJsonObject>
#include <QObject>
#include <QStringList>

// How Skyhand fits into the user's Omarchy desktop: the keyboard shortcut that
// brings the pill back, starting at login, the agent-workspace widget on the
// bar, and the tools the agent needs. A package can't touch the user's own
// config, so Skyhand sets these up from the settings drawer, and puts the bar
// widget in place the first time it runs.
class Integration : public QObject {
    Q_OBJECT
    // The key combination that shows and hides the pill ("SUPER + H"), or
    // empty when there's none.
    Q_PROPERTY(QString shortcut READ shortcut NOTIFY changed)
    Q_PROPERTY(bool startAtLogin READ startAtLogin WRITE setStartAtLogin NOTIFY changed)
    // Programs the agent needs that aren't installed: grim, wtype, sway.
    Q_PROPERTY(QStringList missing READ missing NOTIFY changed)
    // What went wrong setting something up, or empty.
    Q_PROPERTY(QString problem READ problem NOTIFY changed)

public:
    // Tests pass a temp home and config, a fake hyprctl and their own share
    // folder; empty `hyprctl` keeps off the user's Hyprland.
    explicit Integration(const QString &configHome = defaultConfigHome(), const QString &stateFile = defaultStateFile(),
                         const QString &hyprctl = "hyprctl", const QString &shareDir = defaultShareDir(),
                         QObject *parent = nullptr);

    static QString defaultConfigHome();
    static QString defaultStateFile();
    // Where the package keeps the bar widget: <prefix>/share/skyhand.
    static QString defaultShareDir();

    QString shortcut() const { return m_shortcut; }
    bool startAtLogin() const;
    void setStartAtLogin(bool start);
    QStringList missing() const { return m_missing; }
    QString problem() const { return m_problem; }

    // Whether this is the first time Skyhand runs for this user.
    bool firstRun() const { return m_firstRun; }

    // Adds the show/hide shortcut (and one that opens the prompt) to
    // Hyprland's bindings.lua, on keys nothing else uses.
    Q_INVOKABLE void addShortcut();
    // Looks again at the shortcut and the tools.
    Q_INVOKABLE void refresh();
    // Whether a program is on PATH (codex, opencode, claude).
    Q_INVOKABLE bool installed(const QString &program) const;
    // Whether Codex has a login or an API key to work with.
    Q_INVOKABLE bool codexSignedIn() const;
    // Whether Claude Code has a login or an API key to work with.
    Q_INVOKABLE bool claudeSignedIn() const;

    // Puts the bar widget in place on the first run, and keeps its files up
    // to date when Skyhand is updated; never brings it back once removed.
    void setUpBarWidget(const QString &version);

    // Key combinations from `hyprctl binds -j`: the one described as
    // `description`, and the first of `candidates` nothing is bound to.
    static QString boundShortcut(const QByteArray &bindsJson, const QString &description);
    static QString freeShortcut(const QByteArray &bindsJson, const QStringList &candidates);

signals:
    void changed();

private:
    void setProblem(const QString &problem);
    QJsonObject readState() const;
    void writeState(const QJsonObject &state);

    QString m_configHome;
    QString m_stateFile;
    QString m_hyprctl;
    QString m_shareDir;
    int m_refreshId = 0;
    QString m_shortcut;
    QStringList m_missing;
    QString m_problem;
    bool m_firstRun = false;
};
