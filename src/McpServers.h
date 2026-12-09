#pragma once

#include <QJsonArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <functional>

namespace kode::plugins::agents
{

// The setting the MCP servers are kept in (docs/AGENTS.md, stage A9).
inline constexpr auto mcpServersKey = "plugins/agents/settings/mcpServers";

// An MCP server the user configured, given to the agents' sessions: stdio (`command`, its
// `arguments` as typed, `environment` NAME=value lines) or http and sse (`url`, `headers`).
// `agents`: the agents' names it is for; empty: all of them.
struct McpServer {
    struct Header {
        QString name;
        // Empty for a secret one: its value is in the Keychain (secretKey()).
        QString value;
        bool secret{false};

        bool operator==(const Header &) const = default;
    };

    QString name;
    // "stdio", "http" or "sse".
    QString type{QStringLiteral("stdio")};
    QString command;
    QString arguments;
    QString url;
    QStringList environment;
    QStringList agents;
    QList<Header> headers;

    bool operator==(const McpServer &) const = default;
};

[[nodiscard]] QString mcpServersToJson(const QList<McpServer> &servers);
[[nodiscard]] QList<McpServer> mcpServersFromJson(const QString &json);
// A secret header's key in the plugin's Keychain items.
[[nodiscard]] QString secretKey(const QString &server, const QString &header);

// What a session of `agent` is given: the servers for it, as session/new takes them (`secret`
// reads a secret header's value); http and sse only where the agent takes them, the rest named
// in `leftOut`.
struct SessionServers {
    QJsonArray servers;
    QStringList leftOut;
};
[[nodiscard]] SessionServers sessionServers(
    const QList<McpServer> &servers,
    const QString &agent,
    bool http,
    bool sse,
    const std::function<QString(const QString &key)> &secret
);

} // namespace kode::plugins::agents
