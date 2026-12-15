#include "McpServers.h"

#include "AgentConfig.h"
#include "McpAuth.h"

#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

QJsonObject toJson(const McpServer &server)
{
    QJsonArray headers;
    for (const McpServer::Header &header : server.headers) {
        QJsonObject entry{{u"name"_s, header.name}, {u"secret"_s, header.secret}};
        if (!header.secret) {
            entry.insert(u"value"_s, header.value);
        }
        headers.append(entry);
    }
    return {
        {u"name"_s, server.name},
        {u"type"_s, server.type},
        {u"command"_s, server.command},
        {u"arguments"_s, server.arguments},
        {u"url"_s, server.url},
        {u"environment"_s, QJsonArray::fromStringList(server.environment)},
        {u"agents"_s, QJsonArray::fromStringList(server.agents)},
        {u"headers"_s, headers},
    };
}

QStringList stringsOf(const QJsonValue &value)
{
    return value.toVariant().toStringList();
}

McpServer serverFrom(const QJsonObject &object)
{
    McpServer server;
    server.name = object.value(u"name"_s).toString();
    server.type = object.value(u"type"_s).toString(u"stdio"_s);
    server.command = object.value(u"command"_s).toString();
    server.arguments = object.value(u"arguments"_s).toString();
    server.url = object.value(u"url"_s).toString();
    server.environment = stringsOf(object.value(u"environment"_s));
    server.agents = stringsOf(object.value(u"agents"_s));
    for (const auto &value : object.value(u"headers"_s).toArray()) {
        const QJsonObject header{value.toObject()};
        server.headers.append({
            .name = header.value(u"name"_s).toString(),
            .value = header.value(u"value"_s).toString(),
            .secret = header.value(u"secret"_s).toBool(),
        });
    }
    return server;
}

QJsonObject stdioServer(const McpServer &server)
{
    QJsonArray environment;
    for (const QString &line : server.environment) {
        const qsizetype equals{line.indexOf(u'=')};
        if (equals > 0) {
            environment.append(QJsonObject{{u"name"_s, line.left(equals).trimmed()}, {u"value"_s, line.mid(equals + 1)}}
            );
        }
    }
    return {
        {u"name"_s, server.name},
        {u"command"_s, server.command},
        {u"args"_s, QJsonArray::fromStringList(splitArguments(server.arguments))},
        {u"env"_s, environment},
    };
}

QJsonObject urlServer(const McpServer &server, const std::function<QString(const QString &)> &secret)
{
    QJsonArray headers;
    bool authorized{false};
    for (const McpServer::Header &header : server.headers) {
        const QString value{header.secret ? secret(secretKey(server.name, header.name)) : header.value};
        headers.append(QJsonObject{{u"name"_s, header.name}, {u"value"_s, value}});
        authorized = authorized || header.name.compare(u"Authorization"_s, Qt::CaseInsensitive) == 0;
    }
    // Kode's sign-in, unless the user gave one.
    if (const std::optional<McpToken> token{tokenFromJson(secret(oauthKey(server.name)))}; token && !authorized) {
        headers.append(QJsonObject{{u"name"_s, u"Authorization"_s}, {u"value"_s, u"Bearer "_s + token->accessToken}});
    }
    return {{u"type"_s, server.type}, {u"name"_s, server.name}, {u"url"_s, server.url}, {u"headers"_s, headers}};
}

} // namespace

QString mcpServersToJson(const QList<McpServer> &servers)
{
    QJsonArray array;
    std::ranges::transform(servers, std::back_inserter(array), toJson);
    return QString::fromUtf8(QJsonDocument{array}.toJson(QJsonDocument::Compact));
}

QList<McpServer> mcpServersFromJson(const QString &json)
{
    QList<McpServer> servers;
    for (const auto &value : QJsonDocument::fromJson(json.toUtf8()).array()) {
        servers.append(serverFrom(value.toObject()));
    }
    return servers;
}

QString secretKey(const QString &server, const QString &header)
{
    return u"mcp/"_s + server + u"/"_s + header;
}

SessionServers sessionServers(
    const QList<McpServer> &servers,
    const QString &agent,
    bool http,
    bool sse,
    const std::function<QString(const QString &key)> &secret
)
{
    SessionServers session;
    for (const McpServer &server : servers) {
        if (server.name.isEmpty() || (!server.agents.isEmpty() && !server.agents.contains(agent))) {
            continue;
        }
        if (server.type == u"stdio"_s) {
            session.servers.append(stdioServer(server));
        } else if ((server.type == u"http"_s && http) || (server.type == u"sse"_s && sse)) {
            session.servers.append(urlServer(server, secret));
        } else {
            session.leftOut.append(server.name);
        }
    }
    return session;
}

} // namespace kode::plugins::agents
