#pragma once

#include <QObject>
#include <QProcess>
#include <QRegion>
#include <QStringList>
#include <QVariantList>

class AgentCursor;
class AgentWorkspaces;

// The floating pill's state: whether it's on screen, whether the prompt drawer
// is open, and whether dictation is listening. The window follows it, and the
// single-instance socket drives it (`skyhand toggle` from a keybinding).
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool shown READ shown NOTIFY shownChanged)
    Q_PROPERTY(bool drawerOpen READ drawerOpen NOTIFY drawerOpenChanged)
    // The settings drawer, which pops out of the pill like the prompt does.
    // Only one of the two is open at a time.
    Q_PROPERTY(bool settingsOpen READ settingsOpen NOTIFY settingsOpenChanged)
    Q_PROPERTY(bool listening READ listening NOTIFY listeningChanged)
    // What went wrong with dictation, in the backend's own words (its stderr),
    // or empty. The window says it in a translated sentence around it.
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)
    Q_PROPERTY(QString lastPrompt READ lastPrompt NOTIFY lastPromptChanged)

public:
    // Dictation runs `<dictation> toggle` and `<dictation> stop`: Omarchy's own
    // command, which hands off to whichever backend the user picked with
    // `omarchy default dictation`. Tests pass a fake.
    explicit Backend(const QStringList &dictation = {"omarchy", "dictation"}, QObject *parent = nullptr);
    ~Backend() override;

    bool shown() const { return m_shown; }
    bool drawerOpen() const { return m_drawerOpen; }
    bool settingsOpen() const { return m_settingsOpen; }
    // Whether the pill should hold the keyboard: while a drawer is open,
    // unless an agent is typing on the user's screen, where its keys must
    // reach the window it's working in.
    bool wantsKeyboard() const { return (m_drawerOpen || m_settingsOpen) && !m_agentOnScreen; }
    void setAgentOnScreen(bool onScreen);
    bool listening() const { return m_listening; }
    QString problem() const { return m_problem; }
    QString lastPrompt() const { return m_lastPrompt; }

    Q_INVOKABLE void show();
    Q_INVOKABLE void hide();
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void openDrawer();
    Q_INVOKABLE void closeDrawer();
    Q_INVOKABLE void toggleDrawer();
    Q_INVOKABLE void openSettings();
    Q_INVOKABLE void closeSettings();
    Q_INVOKABLE void toggleSettings();
    Q_INVOKABLE void toggleDictation();
    // Dictated text landed in the prompt, so whatever stopped the recording
    // (the dictation app's own key, its silence timeout) it isn't listening now.
    Q_INVOKABLE void dictationArrived();
    Q_INVOKABLE void submit(const QString &prompt);
    Q_INVOKABLE void dismissProblem();

    // The parts of the window that take the pointer, in window coordinates.
    // Everything else passes clicks through to the windows underneath.
    Q_INVOKABLE void setInputRegion(const QVariantList &rects);
    QRegion inputRegion() const { return m_inputRegion; }

    // The agent's cursor and workspaces, which commands also reach.
    void attach(AgentCursor *cursor, AgentWorkspaces *workspaces);

    // A command from the command line or another instance: show, hide,
    // toggle, prompt, settings, stop, quit, demo, or workspace new|close <name>|focus <name>.
    // False for anything else.
    bool handleCommand(const QString &command);
    static bool validCommand(const QStringList &words);
    // Whether a command is about the pill itself, so starting Skyhand for it
    // should show the pill. Agent workspace commands start it hidden.
    static bool showsPill(const QStringList &words);

signals:
    void shownChanged();
    void drawerOpenChanged();
    void settingsOpenChanged();
    void keyboardChanged();
    void pauseRequested();
    void resumeRequested();
    void guideRequested(const QString &prompt);
    void stopRequested();
    void listeningChanged();
    void problemChanged();
    void lastPromptChanged();
    void inputRegionChanged(const QRegion &region);
    void promptSubmitted(const QString &prompt);
    void quitRequested();

private:
    void setShown(bool shown);
    void setDrawerOpen(bool open);
    void setSettingsOpen(bool open);
    void setListening(bool listening);
    void setProblem(const QString &problem);
    void runDictation(const QString &action);
    void nextDictation();

    QStringList m_dictation;
    // Dictation commands waiting their turn; the first is running.
    QStringList m_dictationQueue;
    AgentCursor *m_cursor = nullptr;
    AgentWorkspaces *m_workspaces = nullptr;
    bool m_shown = false;
    bool m_drawerOpen = false;
    bool m_settingsOpen = false;
    bool m_agentOnScreen = false;
    bool m_listening = false;
    QString m_problem;
    QString m_lastPrompt;
    QRegion m_inputRegion;
};
