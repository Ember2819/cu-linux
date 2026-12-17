#include "backend.h"

#include <QRectF>

#include "agentcursor.h"
#include "agentworkspaces.h"

Backend::Backend(const QStringList &dictation, QObject *parent) : QObject(parent), m_dictation(dictation) {}

void Backend::attach(AgentCursor *cursor, AgentWorkspaces *workspaces) {
    m_cursor = cursor;
    m_workspaces = workspaces;
}

bool Backend::validCommand(const QStringList &words) {
    static const QStringList single{"show", "hide", "toggle", "prompt", "settings", "pause", "resume", "stop", "quit", "demo"};
    if (words.size() == 1 && single.contains(words[0]))
        return true;
    if (words.value(0) == "ask" || words.value(0) == "guide")
        return words.size() > 1;
    if (words.value(0) != "workspace")
        return false;
    if (words.size() == 2)
        return words[1] == "new";
    return words.size() == 3 && (words[1] == "close" || words[1] == "focus") && AgentWorkspaces::validName(words[2]);
}

bool Backend::showsPill(const QStringList &words) { return words.value(0) != "workspace" && words.value(0) != "quit"; }

bool Backend::handleCommand(const QString &command) {
    const QStringList words = command.split(' ', Qt::SkipEmptyParts);
    if (!validCommand(words))
        return false;
    const QString verb = words[0];
    if (verb == "guide") {
        show();
        emit guideRequested(command.section(' ', 1).trimmed());
        return true;
    }
    if (verb == "ask") {
        show();
        openDrawer();
        submit(command.section(' ', 1));
        return true;
    }
    if (verb == "show")
        show();
    else if (verb == "hide")
        hide();
    else if (verb == "toggle")
        toggle();
    else if (verb == "prompt") {
        show();
        openDrawer();
    } else if (verb == "settings") {
        show();
        openSettings();
    } else if (verb == "pause")
        emit pauseRequested();
    else if (verb == "resume")
        emit resumeRequested();
    else if (verb == "stop")
        emit stopRequested();
    else if (verb == "quit")
        emit quitRequested();
    else if (verb == "demo") {
        if (!m_cursor)
            return false;
        m_cursor->runDemo();
    } else if (verb == "workspace") {
        if (!m_workspaces)
            return false;
        return m_workspaces->handleCommand(words.mid(1));
    }
    return true;
}

void Backend::show() { setShown(true); }

void Backend::hide() {
    // Hidden, nothing on screen can receive the dictated text, so the drawer
    // closes (and stops any recording) first.
    closeDrawer();
    closeSettings();
    setShown(false);
}

void Backend::toggle() { m_shown ? hide() : show(); }

void Backend::openDrawer() {
    show();
    setSettingsOpen(false);
    setDrawerOpen(true);
}

void Backend::closeDrawer() {
    if (m_listening) {
        runDictation("stop");
        setListening(false);
    }
    setDrawerOpen(false);
}

void Backend::toggleDrawer() { m_drawerOpen ? closeDrawer() : openDrawer(); }

void Backend::openSettings() {
    show();
    closeDrawer();
    setSettingsOpen(true);
}

void Backend::closeSettings() { setSettingsOpen(false); }

void Backend::toggleSettings() { m_settingsOpen ? closeSettings() : openSettings(); }

void Backend::setAgentOnScreen(bool onScreen) {
    if (m_agentOnScreen == onScreen)
        return;
    const bool before = wantsKeyboard();
    m_agentOnScreen = onScreen;
    if (before != wantsKeyboard())
        emit keyboardChanged();
}

void Backend::toggleDictation() {
    // The dictation app types into whatever has the keyboard, so the drawer
    // opens first: its prompt field is where the words should land.
    openDrawer();
    setProblem({});
    const bool start = !m_listening;
    setListening(start);
    runDictation("toggle");
}

void Backend::dictationArrived() { setListening(false); }

void Backend::submit(const QString &prompt) {
    const QString text = prompt.trimmed();
    if (text.isEmpty())
        return;
    m_lastPrompt = text;
    emit lastPromptChanged();
    emit promptSubmitted(text);
}

void Backend::dismissProblem() { setProblem({}); }

void Backend::setInputRegion(const QVariantList &rects) {
    QRegion region;
    for (const QVariant &value : rects)
        region += value.toRectF().toAlignedRect();
    if (region == m_inputRegion)
        return;
    m_inputRegion = region;
    emit inputRegionChanged(region);
}

void Backend::runDictation(const QString &action) {
    if (m_dictation.isEmpty())
        return;
    // One at a time, in order: a stop that overtook the toggle it follows
    // would leave the dictation app recording.
    m_dictationQueue << action;
    if (m_dictationQueue.size() == 1)
        nextDictation();
}

void Backend::nextDictation() {
    if (m_dictationQueue.isEmpty())
        return;
    const QString action = m_dictationQueue.first();
    // Asynchronous, so a slow backend never freezes the pill; it reports back
    // only when something went wrong.
    auto *process = new QProcess(this);
    process->setProgram(m_dictation.first());
    process->setArguments(m_dictation.mid(1) << action);
    auto done = [this, process] {
        process->deleteLater();
        m_dictationQueue.removeFirst();
        nextDictation();
    };
    connect(process, &QProcess::errorOccurred, this, [this, process, done](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            setListening(false);
            setProblem(process->program() + ": " + process->errorString());
            done();
        }
    });
    connect(process, &QProcess::finished, this, [this, process, action, done](int code, QProcess::ExitStatus status) {
        if (code != 0 || status != QProcess::NormalExit) {
            const QStringList lines = QString::fromUtf8(process->readAllStandardError()).trimmed().split('\n');
            if (action == "toggle")
                setListening(false);
            setProblem(lines.last().isEmpty() ? QString("exit %1").arg(code) : lines.last());
        }
        done();
    });
    process->start();
}

void Backend::setShown(bool shown) {
    if (m_shown == shown)
        return;
    m_shown = shown;
    emit shownChanged();
}

void Backend::setDrawerOpen(bool open) {
    if (m_drawerOpen == open)
        return;
    const bool before = wantsKeyboard();
    m_drawerOpen = open;
    emit drawerOpenChanged();
    if (before != wantsKeyboard())
        emit keyboardChanged();
}

void Backend::setSettingsOpen(bool open) {
    if (m_settingsOpen == open)
        return;
    const bool before = wantsKeyboard();
    m_settingsOpen = open;
    emit settingsOpenChanged();
    if (before != wantsKeyboard())
        emit keyboardChanged();
}

void Backend::setListening(bool listening) {
    if (m_listening == listening)
        return;
    m_listening = listening;
    emit listeningChanged();
}

void Backend::setProblem(const QString &problem) {
    if (m_problem == problem)
        return;
    m_problem = problem;
    emit problemChanged();
}

Backend::~Backend() {
    // Quitting mid-call, give what was asked of the system a moment to finish
    // rather than kill it halfway.
    for (QProcess *process : findChildren<QProcess *>())
        process->waitForFinished(500);
}
