#pragma once

#include <QLocalServer>
#include <QObject>
#include <QString>

// Keeps Skyhand to one running copy. The first one listens on a socket in the
// runtime directory; a later `skyhand toggle` (a keybinding) hands its command
// to it and exits at once, without starting a GUI.
class Instance : public QObject {
    Q_OBJECT

public:
    explicit Instance(const QString &path = defaultPath(), QObject *parent = nullptr);

    static QString defaultPath();
    // Sends one command to the copy listening at path. False when none is.
    // Plain sockets, so it works before any Qt application object exists.
    static bool send(const QString &path, const QByteArray &command);

    bool listen();
    QString path() const { return m_path; }

signals:
    void command(const QString &command);

private:
    QString m_path;
    QLocalServer m_server;
};
