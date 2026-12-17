#include "mcpserver.h"

#include <QJsonArray>
#include <QJsonDocument>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "computer.h"

namespace McpServer {

namespace {

QJsonObject reply(const QJsonValue &id, const QJsonObject &result) {
    return QJsonObject{{"jsonrpc", "2.0"}, {"id", id}, {"result", result}};
}

QJsonObject failure(const QJsonValue &id, int code, const QString &message) {
    return QJsonObject{{"jsonrpc", "2.0"}, {"id", id}, {"error", QJsonObject{{"code", code}, {"message", message}}}};
}

bool sendAll(int fd, const QByteArray &data) {
    qsizetype sent = 0;
    while (sent < data.size()) {
        const ssize_t n = ::send(fd, data.constData() + sent, size_t(data.size() - sent), MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return false;
        sent += n;
    }
    return true;
}

} // namespace

QJsonObject handle(const QJsonObject &message, const Forward &forward, bool guide) {
    const QString method = message.value("method").toString();
    const QJsonValue id = message.value("id");
    // Notifications (initialized, cancelled) have no id and want no answer.
    if (!message.contains("id"))
        return {};
    if (method == "initialize") {
        QString version = message.value("params").toObject().value("protocolVersion").toString();
        if (version.isEmpty())
            version = "2025-06-18";
        return reply(id, QJsonObject{
                             {"protocolVersion", version},
                             {"capabilities", QJsonObject{{"tools", QJsonObject{}}}},
                             {"serverInfo", QJsonObject{{"name", "skyhand"}, {"version", SKYHAND_VERSION}}},
                             {"instructions", "Skyhand's tools see and use the computer's screen. Use the attached "
                                              "screen if provided, otherwise call screenshot. Review each "
                                              "action's result before acting again."},
                         });
    }
    if (method == "ping")
        return reply(id, {});
    if (method == "tools/list") {
        QJsonArray tools;
        for (const auto &tool : Computer::tools())
            if (!guide || Computer::guideTool(tool.toObject().value("name").toString()))
                tools << tool;
        return reply(id, QJsonObject{{"tools", tools}});
    }
    if (method == "tools/call") {
        const QJsonObject params = message.value("params").toObject();
        return reply(id, forward(params.value("name").toString(), params.value("arguments").toObject()));
    }
    if (method == "resources/list")
        return reply(id, QJsonObject{{"resources", QJsonArray{}}});
    if (method == "prompts/list")
        return reply(id, QJsonObject{{"prompts", QJsonArray{}}});
    return failure(id, -32601, "No method " + method);
}

QJsonObject forward(const QString &socket, const QString &token, const QString &tool, const QJsonObject &arguments) {
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return toolText("Skyhand couldn't open a socket.", true);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    const QByteArray path = socket.toLocal8Bit();
    std::strncpy(address.sun_path, path.constData(), sizeof(address.sun_path) - 1);
    if (::connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0) {
        ::close(fd);
        return toolText("Skyhand isn't running, so the computer can't be used.", true);
    }
    const QByteArray request =
        QJsonDocument(QJsonObject{{"token", token}, {"tool", tool}, {"arguments", arguments}}).toJson(QJsonDocument::Compact)
        + '\n';
    if (!sendAll(fd, request)) {
        ::close(fd);
        return toolText("Skyhand stopped answering.", true);
    }
    // Skyhand answers with one line once the action and its screenshot are
    // done, then hangs up.
    QByteArray response;
    char buffer[65536];
    for (;;) {
        const ssize_t n = ::recv(fd, buffer, sizeof(buffer), 0);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        response.append(buffer, n);
        if (response.endsWith('\n'))
            break;
    }
    ::close(fd);
    const QJsonObject result = QJsonDocument::fromJson(response).object();
    if (!result.contains("content"))
        return toolText("Skyhand stopped the run.", true);
    return result;
}

int run(const QString &socket, const QString &token, bool guide) {
    std::ios::sync_with_stdio(false);
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty())
            continue;
        QJsonParseError error{};
        const QJsonDocument document = QJsonDocument::fromJson(QByteArray::fromStdString(line), &error);
        QJsonObject response;
        if (error.error != QJsonParseError::NoError || !document.isObject())
            response = failure(QJsonValue::Null, -32700, "Not JSON");
        else
            response = handle(document.object(), [&](const QString &tool, const QJsonObject &arguments) {
                return McpServer::forward(socket, token, tool, arguments);
            }, guide);
        if (response.isEmpty())
            continue;
        const QByteArray out = QJsonDocument(response).toJson(QJsonDocument::Compact) + '\n';
        std::fwrite(out.constData(), 1, size_t(out.size()), stdout);
        std::fflush(stdout);
    }
    return 0;
}

} // namespace McpServer
