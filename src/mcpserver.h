#pragma once

#include <QJsonObject>
#include <QString>
#include <functional>

// `skyhand mcp --run TOKEN`: the MCP server the agent CLI (Codex or OpenCode)
// starts to get Skyhand's tools. It speaks JSON-RPC on stdin and stdout and
// hands every tool call to the running Skyhand over its control socket, which
// does the work on the screen and answers with the result.
namespace McpServer {

// Sends a tool call to Skyhand and waits for its result.
using Forward = std::function<QJsonObject(const QString &tool, const QJsonObject &arguments)>;

// The response to one JSON-RPC message, or an empty object for a
// notification, which gets none.
QJsonObject handle(const QJsonObject &message, const Forward &forward, bool guide = false);

// A tool call over the control socket: one JSON line out, one back.
QJsonObject forward(const QString &socket, const QString &token, const QString &tool, const QJsonObject &arguments);

// The stdio loop; returns the exit code.
int run(const QString &socket, const QString &token, bool guide = false);

} // namespace McpServer
