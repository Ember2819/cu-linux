#pragma once

#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QTimer>

class QNetworkReply;
class Settings;

// Keeps Skyhand up to date from its GitHub releases. Each release carries the
// Arch package; installing one goes through pacman, with polkit asking for the
// password, and then Skyhand restarts into the new version.
class Updater : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString version READ version CONSTANT)
    // idle, checking, current, available, downloading, installing, none
    // (nothing released yet), failed, or source (built by hand, so not
    // something a package can replace).
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // The newest release's version, once checked.
    Q_PROPERTY(QString latest READ latest NOTIFY changed)
    // What went wrong, when it failed.
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    // 0 to 1 while downloading.
    Q_PROPERTY(qreal progress READ progress NOTIFY changed)
    Q_PROPERTY(QString releaseUrl READ releaseUrl NOTIFY changed)

public:
    struct Release {
        QString version;
        QString url;       // the release's page
        QString asset;     // the package's file name
        QString download;  // where to fetch it
        QString digest;    // "sha256:...", when GitHub gives one
        bool valid() const { return !version.isEmpty(); }
    };

    // Tests pass their own API root (a local server) and say whether this
    // copy came from a package.
    Updater(Settings *settings, const QString &repo = SKYHAND_UPDATE_REPO, const QString &api = "https://api.github.com",
            bool packaged = installedByPackage(), QObject *parent = nullptr);

    QString version() const { return SKYHAND_VERSION; }
    QString state() const { return m_state; }
    QString latest() const { return m_release.version; }
    QString problem() const { return m_problem; }
    qreal progress() const { return m_progress; }
    QString releaseUrl() const { return m_release.url; }

    Q_INVOKABLE void check();
    Q_INVOKABLE void install();

    // Whether Skyhand runs from a package pacman can update.
    static bool installedByPackage();
    // The release in GitHub's JSON for its latest release, with the Arch
    // package for this machine.
    static Release parseRelease(const QByteArray &json, const QString &arch = currentArch());
    static QString currentArch();
    static bool newer(const QString &candidate, const QString &current);

signals:
    void changed();
    // Installed: the running copy should give way to the new one.
    void restartRequested();

private:
    void setState(const QString &state, const QString &problem = {});
    void installFile(const QString &path);
    void inTerminal(const QString &path);

    Settings *m_settings;
    QString m_repo;
    QString m_api;
    bool m_packaged;
    QString m_state = "idle";
    QString m_problem;
    qreal m_progress = 0;
    Release m_release;
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    QTimer m_daily;
};
