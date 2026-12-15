#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <optional>
#include <utility>

namespace kode::plugins::agents
{

// An http or sse MCP server's OAuth sign-in, made by Kode and given to every agent as an
// Authorization header (docs/AGENTS.md, stage A9): kept in the Keychain under oauthKey().
struct McpToken {
    QString accessToken;
    QString refreshToken;
    QString tokenEndpoint;
    QString clientId;
    QString clientSecret;
    QString resource;
    // Milliseconds since the epoch; 0: not told.
    qint64 expiresAt{0};
};

[[nodiscard]] QString oauthKey(const QString &server);
[[nodiscard]] QString tokenToJson(const McpToken &token);
[[nodiscard]] std::optional<McpToken> tokenFromJson(const QString &json);
// A token endpoint's answer over `base` (its refresh token kept when none comes).
[[nodiscard]] std::optional<McpToken> tokenFromAnswer(const QByteArray &body, McpToken base, qint64 now);
// Ending within five minutes, and renewable.
[[nodiscard]] bool needsRefresh(const McpToken &token, qint64 now);

// A parameter of a WWW-Authenticate header (resource_metadata, scope); empty when absent.
[[nodiscard]] QString authenticateParameter(const QString &header, const QString &name);
// Where a server's protected resource metadata may be (RFC 9728), in order.
[[nodiscard]] QList<QUrl> protectedResourceUrls(const QUrl &server);
// Where an authorization server's metadata may be (RFC 8414, OpenID), in order.
[[nodiscard]] QList<QUrl> authorizationServerUrls(const QUrl &issuer);

// PKCE (S256).
[[nodiscard]] QByteArray randomToken();
[[nodiscard]] QByteArray pkceChallenge(const QByteArray &verifier);

using FormFields = QList<std::pair<QString, QString>>;
// application/x-www-form-urlencoded, empty values left out.
[[nodiscard]] QByteArray formBody(const FormFields &fields);
[[nodiscard]] QUrl withQuery(const QUrl &url, const FormFields &fields);

} // namespace kode::plugins::agents
