#include "updater.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QProcess>
#include <QStandardPaths>
#include <QSysInfo>
#include <QVersionNumber>

#include "settings.h"

Updater::Updater(Settings *settings, const QString &repo, const QString &api, bool packaged, QObject *parent)
    : QObject(parent), m_settings(settings), m_repo(repo), m_api(api), m_packaged(packaged) {
    // Checked a little after starting, then once a day, while the user wants.
    m_daily.setInterval(24 * 3600 * 1000);
    connect(&m_daily, &QTimer::timeout, this, [this] {
        if (m_settings->checkUpdates())
            check();
    });
    if (!m_api.isEmpty() && !m_repo.isEmpty()) {
        m_daily.start();
        QTimer::singleShot(15000, this, [this] {
            if (m_settings->checkUpdates())
                check();
        });
    }
}

bool Updater::installedByPackage() {
    // Packages install under /usr; a build installed by hand lives elsewhere.
    return QCoreApplication::applicationFilePath().startsWith("/usr/")
           && !QStandardPaths::findExecutable("pacman").isEmpty();
}

QString Updater::currentArch() {
    const QString cpu = QSysInfo::currentCpuArchitecture();
    return cpu == "arm64" ? "aarch64" : cpu == "x86_64" ? "x86_64" : cpu;
}

bool Updater::newer(const QString &candidate, const QString &current) {
    return QVersionNumber::compare(QVersionNumber::fromString(candidate), QVersionNumber::fromString(current)) > 0;
}

Updater::Release Updater::parseRelease(const QByteArray &json, const QString &arch) {
    Release release;
    const QJsonObject object = QJsonDocument::fromJson(json).object();
    if (object.value("draft").toBool() || object.value("prerelease").toBool())
        return release;
    QString tag = object.value("tag_name").toString();
    if (tag.startsWith('v'))
        tag.remove(0, 1);
    if (QVersionNumber::fromString(tag).isNull())
        return release;
    for (const QJsonValue &value : object.value("assets").toArray()) {
        const QJsonObject asset = value.toObject();
        const QString name = asset.value("name").toString();
        // skyhand-0.3.0-1-x86_64.pkg.tar.zst, or -any for a package that
        // runs anywhere.
        if (name.startsWith("skyhand-") && name.endsWith(".pkg.tar.zst")
            && (name.contains("-" + arch + ".") || name.contains("-any."))) {
            release.asset = name;
            release.download = asset.value("browser_download_url").toString();
            release.digest = asset.value("digest").toString();
            break;
        }
    }
    if (release.download.isEmpty())
        return release;
    release.version = tag;
    release.url = object.value("html_url").toString();
    return release;
}

void Updater::setState(const QString &state, const QString &problem) {
    m_state = state;
    m_problem = problem;
    emit changed();
}

void Updater::check() {
    if (m_state == "checking" || m_state == "downloading" || m_state == "installing")
        return;
    setState("checking");
    QNetworkRequest request(QUrl(QString("%1/repos/%2/releases/latest").arg(m_api, m_repo)));
    request.setRawHeader("Accept", "application/vnd.github+json");
    request.setRawHeader("User-Agent", "skyhand-updater");
    request.setTransferTimeout(20000);
    QNetworkReply *reply = m_network.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 404) {
            // No release yet, or the repository isn't public.
            setState("none");
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            setState("failed", reply->errorString());
            return;
        }
        const Release release = parseRelease(reply->readAll());
        if (!release.valid()) {
            setState("none");
            return;
        }
        m_release = release;
        if (!newer(release.version, version()))
            setState("current");
        else
            setState(m_packaged ? "available" : "source");
    });
}

void Updater::install() {
    if (m_state != "available" || !m_release.valid())
        return;
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/skyhand/updates";
    QDir().mkpath(directory);
    const QString path = directory + "/" + QFileInfo(m_release.asset).fileName();
    m_progress = 0;
    setState("downloading");
    QNetworkRequest request{QUrl(m_release.download)};
    request.setRawHeader("User-Agent", "skyhand-updater");
    request.setTransferTimeout(60000);
    QNetworkReply *reply = m_network.get(request);
    m_reply = reply;
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        m_progress = total > 0 ? qreal(received) / total : 0;
        emit changed();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, path] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            setState("available", reply->errorString());
            return;
        }
        const QByteArray data = reply->readAll();
        // GitHub states each file's checksum; a download that doesn't match
        // it isn't installed.
        if (m_release.digest.startsWith("sha256:")) {
            const QByteArray sum = QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
            if (sum != m_release.digest.mid(7).toLatin1()) {
                setState("available", tr("The download didn't match its checksum."));
                return;
            }
        }
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()) {
            setState("available", file.errorString());
            return;
        }
        file.close();
        installFile(path);
    });
}

void Updater::installFile(const QString &path) {
    setState("installing");
    auto *process = new QProcess(this);
    process->setProcessChannelMode(QProcess::MergedChannels);
    connect(process, &QProcess::finished, this, [this, process, path](int code) {
        process->deleteLater();
        const QString output = QString::fromUtf8(process->readAll()).trimmed();
        if (code == 0) {
            setState("current");
            QFile::remove(path);
            emit restartRequested();
        } else if (code == 126) {
            // The password prompt was dismissed.
            setState("available");
        } else if (code == 127) {
            // No polkit agent to ask for the password: a terminal asks instead.
            inTerminal(path);
        } else {
            setState("available", output.section('\n', -1));
        }
    });
    connect(process, &QProcess::errorOccurred, this, [this, process, path](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        process->deleteLater();
        inTerminal(path);
    });
    process->start("pkexec", {"pacman", "-U", "--noconfirm", path});
}

void Updater::inTerminal(const QString &path) {
    QProcess::startDetached("xdg-terminal-exec",
                            {"sh", "-c",
                             QString("sudo pacman -U '%1' && echo && echo 'Done. Restart Skyhand to use it.'; "
                                     "read -n1 -rsp 'Press a key to close.'")
                                 .arg(path)});
    setState("available", tr("Finish the update in the terminal, then restart Skyhand."));
}
