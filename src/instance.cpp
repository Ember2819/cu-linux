#include "instance.h"

#include <QDir>
#include <QLocalSocket>

#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

Instance::Instance(const QString &path, QObject *parent) : QObject(parent), m_path(path) {
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&m_server, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket *socket = m_server.nextPendingConnection()) {
            connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            connect(socket, &QLocalSocket::readyRead, this, [this, socket] {
                while (socket->canReadLine())
                    emit command(QString::fromUtf8(socket->readLine()).trimmed());
            });
        }
    });
}

QString Instance::defaultPath() {
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (!runtime.isEmpty())
        return runtime + "/skyhand.sock";
    return QDir::tempPath() + QString("/skyhand-%1.sock").arg(getuid());
}

bool Instance::send(const QString &path, const QByteArray &command) {
    const QByteArray file = path.toLocal8Bit();
    sockaddr_un address{};
    if (file.size() >= qsizetype(sizeof(address.sun_path)))
        return false;
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, file.constData(), file.size());

    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return false;
    bool sent = ::connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0;
    const QByteArray line = command + '\n';
    for (qsizetype written = 0; sent && written < line.size();) {
        // MSG_NOSIGNAL: a copy quitting mid-send is a failed send, not a SIGPIPE.
        const ssize_t n = ::send(fd, line.constData() + written, line.size() - written, MSG_NOSIGNAL);
        sent = n > 0;
        written += n;
    }
    ::close(fd);
    return sent;
}

bool Instance::listen() {
    // Nothing answered send(), so a socket file left here is from a copy that
    // crashed: clear it rather than refuse to start.
    QLocalServer::removeServer(m_path);
    return m_server.listen(m_path);
}
