#include "integration.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>

namespace {

// Hyprland's modifier bits, as `hyprctl binds -j` reports them.
const QList<QPair<QString, int>> modifiers{{"SUPER", 64}, {"CTRL", 4}, {"ALT", 8}, {"SHIFT", 1}};

QString describe(int modmask, const QString &key) {
    QStringList parts;
    for (const auto &[name, bit] : modifiers)
        if (modmask & bit)
            parts << name;
    parts << key.toUpper();
    return parts.join(" + ");
}

QString readAll(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

bool copyTree(const QString &from, const QString &to) {
    QDir().mkpath(to);
    QDirIterator it(from, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString source = it.next();
        const QString target = to + "/" + QDir(from).relativeFilePath(source);
        QDir().mkpath(QFileInfo(target).absolutePath());
        QFile::remove(target);
        if (!QFile::copy(source, target))
            return false;
    }
    return true;
}

} // namespace

Integration::Integration(const QString &configHome, const QString &stateFile, const QString &hyprctl,
                         const QString &shareDir, QObject *parent)
    : QObject(parent), m_configHome(configHome), m_stateFile(stateFile), m_hyprctl(hyprctl), m_shareDir(shareDir) {
    m_firstRun = !m_stateFile.isEmpty() && !QFileInfo::exists(m_stateFile);
    refresh();
}

QString Integration::defaultConfigHome() {
    const QString config = qEnvironmentVariable("XDG_CONFIG_HOME");
    return config.isEmpty() ? QDir::homePath() + "/.config" : config;
}

QString Integration::defaultStateFile() {
    QString state = qEnvironmentVariable("XDG_STATE_HOME");
    if (state.isEmpty())
        state = QDir::homePath() + "/.local/state";
    return state + "/skyhand/integration.json";
}

QString Integration::defaultShareDir() {
    // bin/skyhand next to share/skyhand, wherever the prefix is.
    return QDir::cleanPath(QCoreApplication::applicationDirPath() + "/../share/skyhand");
}

QString Integration::boundShortcut(const QByteArray &bindsJson, const QString &description) {
    for (const QJsonValue &value : QJsonDocument::fromJson(bindsJson).array()) {
        const QJsonObject bind = value.toObject();
        if (bind.value("description").toString() == description)
            return describe(bind.value("modmask").toInt(), bind.value("key").toString());
    }
    return {};
}

QString Integration::freeShortcut(const QByteArray &bindsJson, const QStringList &candidates) {
    QStringList taken;
    for (const QJsonValue &value : QJsonDocument::fromJson(bindsJson).array()) {
        const QJsonObject bind = value.toObject();
        if (bind.value("submap").toString().isEmpty())
            taken << describe(bind.value("modmask").toInt(), bind.value("key").toString());
    }
    for (const QString &candidate : candidates)
        if (!taken.contains(candidate))
            return candidate;
    return {};
}

void Integration::refresh() {
    QStringList missing;
    for (const char *program : {"grim", "wtype", "sway"})
        if (!installed(program))
            missing << program;
    if (missing != m_missing) {
        m_missing = missing;
        emit changed();
    }
    if (m_hyprctl.isEmpty())
        return;
    // Opening settings and starting the app must not wait for the compositor.
    auto *binds = new QProcess(this);
    const int id = ++m_refreshId;
    connect(binds, &QProcess::errorOccurred, binds, [binds](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            binds->deleteLater();
    });
    connect(binds, &QProcess::finished, this, [this, binds, id](int code, QProcess::ExitStatus status) {
        binds->deleteLater();
        if (id != m_refreshId || code || status != QProcess::NormalExit)
            return;
        const QString shortcut = boundShortcut(binds->readAllStandardOutput(), "Skyhand");
        if (shortcut != m_shortcut) {
            m_shortcut = shortcut;
            emit changed();
        }
    });
    QTimer::singleShot(2000, binds, &QProcess::kill);
    binds->start(m_hyprctl, {"binds", "-j"});
}

bool Integration::installed(const QString &program) const { return !QStandardPaths::findExecutable(program).isEmpty(); }

bool Integration::codexSignedIn() const {
    if (!qEnvironmentVariable("OPENAI_API_KEY").isEmpty())
        return true;
    QString codexHome = qEnvironmentVariable("CODEX_HOME");
    if (codexHome.isEmpty())
        codexHome = QDir::homePath() + "/.codex";
    return QFileInfo::exists(codexHome + "/auth.json");
}

bool Integration::claudeSignedIn() const {
    if (!qEnvironmentVariable("ANTHROPIC_API_KEY").isEmpty() || !qEnvironmentVariable("CLAUDE_CODE_OAUTH_TOKEN").isEmpty())
        return true;
    QString claudeHome = qEnvironmentVariable("CLAUDE_CONFIG_DIR");
    if (claudeHome.isEmpty())
        claudeHome = QDir::homePath() + "/.claude";
    if (QFileInfo::exists(claudeHome + "/.credentials.json"))
        return true;
    // A login can also live in ~/.claude.json, as the account it's for.
    QFile state(QDir::homePath() + "/.claude.json");
    return state.open(QIODevice::ReadOnly) &&
           QJsonDocument::fromJson(state.readAll()).object().value("oauthAccount").isObject();
}

void Integration::addShortcut() {
    if (m_hyprctl.isEmpty())
        return;
    const QString bindings = m_configHome + "/hypr/bindings.lua";
    if (!QFileInfo::exists(bindings)) {
        setProblem(tr("Couldn't find Hyprland's bindings.lua. Bind a key to \"skyhand toggle\" yourself."));
        return;
    }
    QProcess binds;
    binds.start(m_hyprctl, {"binds", "-j"});
    binds.waitForFinished(2000);
    const QByteArray json = binds.readAllStandardOutput();
    if (!boundShortcut(json, "Skyhand").isEmpty()) {
        refresh();
        return;
    }
    const QString toggle = freeShortcut(json, {"SUPER + H", "SUPER + ALT + H", "SUPER + CTRL + ALT + H"});
    const QString prompt = freeShortcut(json, {"SUPER + SHIFT + H", "SUPER + ALT + SHIFT + H"});
    if (toggle.isEmpty()) {
        setProblem(tr("Every key Skyhand would use is taken. Bind one to \"skyhand toggle\" yourself."));
        return;
    }
    QString lines = "\n-- Skyhand: show or hide the floating pill, or open it ready to type.\n";
    lines += QString("o.bind(\"%1\", \"Skyhand\", { launch = \"skyhand toggle\" })\n").arg(toggle);
    if (!prompt.isEmpty())
        lines += QString("o.bind(\"%1\", \"Skyhand prompt\", { launch = \"skyhand prompt\" })\n").arg(prompt);
    // A copy first, the way Omarchy's own tools change it.
    QFile::copy(bindings, bindings + ".bak.skyhand");
    QFile file(bindings);
    if (!file.open(QIODevice::Append) || file.write(lines.toUtf8()) < 0) {
        setProblem(file.errorString());
        return;
    }
    file.close();
    setProblem({});
    // Hyprland reloads its config when it changes; asking makes sure.
    QProcess::execute(m_hyprctl, {"reload"});
    QTimer::singleShot(800, this, &Integration::refresh);
}

bool Integration::startAtLogin() const { return QFileInfo::exists(m_configHome + "/autostart/skyhand.desktop"); }

void Integration::setStartAtLogin(bool start) {
    const QString path = m_configHome + "/autostart/skyhand.desktop";
    if (start == startAtLogin())
        return;
    if (start) {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QSaveFile file(path);
        if (file.open(QIODevice::WriteOnly)) {
            file.write("[Desktop Entry]\nType=Application\nName=Skyhand\nComment=A floating pill for asking your "
                       "computer to do things\nExec=skyhand show\nIcon=skyhand\nTerminal=false\n"
                       "X-GNOME-Autostart-enabled=true\n");
            file.commit();
        }
    } else {
        QFile::remove(path);
    }
    emit changed();
}

QJsonObject Integration::readState() const { return QJsonDocument::fromJson(readAll(m_stateFile).toUtf8()).object(); }

void Integration::writeState(const QJsonObject &state) {
    if (m_stateFile.isEmpty())
        return;
    QDir().mkpath(QFileInfo(m_stateFile).absolutePath());
    QSaveFile file(m_stateFile);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(state).toJson());
        file.commit();
    }
}

void Integration::setUpBarWidget(const QString &version) {
    QJsonObject state = readState();
    const QString source = m_shareDir + "/shell/skyhand.agents";
    const QString target = m_configHome + "/omarchy/plugins/skyhand.agents";
    const bool omarchy = installed("omarchy") && QFileInfo::exists(source + "/manifest.json");
    if (omarchy && state.value("barWidget").toString() != version) {
        const bool before = state.contains("barWidget");
        // First time: put it in. After that, only update what's still there.
        if (!before || QFileInfo::exists(target)) {
            const bool fresh = !QFileInfo::exists(target);
            if (copyTree(source, target) && fresh && !m_hyprctl.isEmpty()) {
                // The shell needs a moment to see a new plugin folder.
                QTimer::singleShot(2500, this, [] {
                    QProcess::startDetached("omarchy",
                                            {"plugin", "enable", "skyhand.agents", "--after", "omarchy.workspaces"});
                });
            }
        }
        state.insert("barWidget", version);
    }
    state.insert("version", version);
    writeState(state);
}

void Integration::setProblem(const QString &problem) {
    if (problem == m_problem)
        return;
    m_problem = problem;
    emit changed();
}
