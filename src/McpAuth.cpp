#include "McpAuth.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

constexpr qint64 kRefreshMargin{qint64{5} * 60 * 1000};
constexpr qsizetype kTokenBytes{32};

QByteArray base64Url(const QByteArray &bytes)
{
    return bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

QString originOf(const QUrl &url)
{
    return url.adjusted(QUrl::RemovePath | QUrl::RemoveQuery | QUrl::RemoveFragment | QUrl::RemoveUserInfo)
        .toString(QUrl::StripTrailingSlash);
}

QString pathOf(const QUrl &url)
{
    QString path{url.path()};
    while (path.endsWith(u'/')) {
        path.chop(1);
    }
    return path;
}

} // namespace

QString oauthKey(const QString &server)
{
    return u"mcp/"_s + server + u"/oauth"_s;
}

QString tokenToJson(const McpToken &token)
{
    const QJsonObject object{
        {u"accessToken"_s, token.accessToken},
        {u"refreshToken"_s, token.refreshToken},
        {u"tokenEndpoint"_s, token.tokenEndpoint},
        {u"clientId"_s, token.clientId},
        {u"clientSecret"_s, token.clientSecret},
        {u"resource"_s, token.resource},
        {u"expiresAt"_s, token.expiresAt},
    };
    return QString::fromUtf8(QJsonDocument{object}.toJson(QJsonDocument::Compact));
}

std::optional<McpToken> tokenFromJson(const QString &json)
{
    const QJsonObject object{QJsonDocument::fromJson(json.toUtf8()).object()};
    McpToken token{
        .accessToken = object.value(u"accessToken"_s).toString(),
        .refreshToken = object.value(u"refreshToken"_s).toString(),
        .tokenEndpoint = object.value(u"tokenEndpoint"_s).toString(),
        .clientId = object.value(u"clientId"_s).toString(),
        .clientSecret = object.value(u"clientSecret"_s).toString(),
        .resource = object.value(u"resource"_s).toString(),
        .expiresAt = object.value(u"expiresAt"_s).toInteger(),
    };
    if (token.accessToken.isEmpty()) {
        return std::nullopt;
    }
    return token;
}

std::optional<McpToken> tokenFromAnswer(const QByteArray &body, McpToken base, qint64 now)
{
    const QJsonObject object{QJsonDocument::fromJson(body).object()};
    const QString access{object.value(u"access_token"_s).toString()};
    if (access.isEmpty()) {
        return std::nullopt;
    }
    base.accessToken = access;
    if (const QString refresh{object.value(u"refresh_token"_s).toString()}; !refresh.isEmpty()) {
        base.refreshToken = refresh;
    }
    const qint64 expiresIn{object.value(u"expires_in"_s).toInteger()};
    base.expiresAt = expiresIn > 0 ? now + (expiresIn * 1000) : 0;
    return base;
}

bool needsRefresh(const McpToken &token, qint64 now)
{
    return token.expiresAt > 0 && !token.refreshToken.isEmpty() && !token.tokenEndpoint.isEmpty() &&
           token.expiresAt - now < kRefreshMargin;
}

QString authenticateParameter(const QString &header, const QString &name)
{
    const QRegularExpression pattern{
        u"(?:^|[\\s,])"_s + QRegularExpression::escape(name) + u"\\s*=\\s*(?:\"([^\"]*)\"|([^\\s,]+))"_s,
        QRegularExpression::CaseInsensitiveOption
    };
    const QRegularExpressionMatch match{pattern.match(header)};
    if (!match.hasMatch()) {
        return {};
    }
    return match.captured(1).isEmpty() ? match.captured(2) : match.captured(1);
}

QList<QUrl> protectedResourceUrls(const QUrl &server)
{
    const QString base{originOf(server) + u"/.well-known/oauth-protected-resource"_s};
    const QString path{pathOf(server)};
    QList<QUrl> urls;
    if (!path.isEmpty()) {
        urls.emplace_back(base + path);
    }
    urls.emplace_back(base);
    return urls;
}

QList<QUrl> authorizationServerUrls(const QUrl &issuer)
{
    const QString origin{originOf(issuer)};
    const QString path{pathOf(issuer)};
    if (path.isEmpty()) {
        return {
            QUrl{origin + u"/.well-known/oauth-authorization-server"_s},
            QUrl{origin + u"/.well-known/openid-configuration"_s},
        };
    }
    return {
        QUrl{origin + u"/.well-known/oauth-authorization-server"_s + path},
        QUrl{origin + u"/.well-known/openid-configuration"_s + path},
        QUrl{origin + path + u"/.well-known/openid-configuration"_s},
    };
}

QByteArray randomToken()
{
    QByteArray bytes(kTokenBytes, '\0');
    std::ranges::generate(bytes, [] { return static_cast<char>(QRandomGenerator::system()->bounded(256)); });
    return base64Url(bytes);
}

QByteArray pkceChallenge(const QByteArray &verifier)
{
    return base64Url(QCryptographicHash::hash(verifier, QCryptographicHash::Sha256));
}

QByteArray formBody(const FormFields &fields)
{
    QByteArrayList parts;
    for (const auto &[name, value] : fields) {
        if (!value.isEmpty()) {
            parts.append(QUrl::toPercentEncoding(name) + '=' + QUrl::toPercentEncoding(value));
        }
    }
    return parts.join('&');
}

QUrl withQuery(const QUrl &url, const FormFields &fields)
{
    QUrl result{url};
    const QByteArray query{formBody(fields)};
    result.setQuery(
        url.hasQuery() ? url.query(QUrl::FullyEncoded) + u'&' + QString::fromLatin1(query) : QString::fromLatin1(query),
        QUrl::StrictMode
    );
    return result;
}

} // namespace kode::plugins::agents
