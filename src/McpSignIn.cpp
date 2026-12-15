#include "McpSignIn.h"

#include <Kode/Sdk/Http.h>

#include <QDateTime>
#include <QDesktopServices>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpSocket>
#include <QUrlQuery>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

constexpr double kTimeout{30};
constexpr qint32 kUnauthorized{401};
constexpr qint32 kOk{200};
constexpr qint32 kCreated{201};
constexpr std::chrono::minutes kConsentTime{5};

QJsonObject objectOf(qint32 status, const QByteArray &body)
{
    return status == kOk ? QJsonDocument::fromJson(body).object() : QJsonObject{};
}

QString originOf(const QUrl &url)
{
    return url.adjusted(QUrl::RemovePath | QUrl::RemoveQuery | QUrl::RemoveFragment | QUrl::RemoveUserInfo)
        .toString(QUrl::StripTrailingSlash);
}

QByteArray page(QByteArrayView status, const QString &text)
{
    const QByteArray body{
        "<!DOCTYPE html><meta charset=\"utf-8\"><title>Kode</title>"
        "<body style=\"font: 15px -apple-system; margin: 40px\">" +
        text.toHtmlEscaped().toUtf8() + "</body>"
    };
    return "HTTP/1.1 " + status.toByteArray() +
           "\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: " + QByteArray::number(body.size()) +
           "\r\nConnection: close\r\n\r\n" + body;
}

} // namespace

McpSignIn::McpSignIn(const QUrl &server, bool sse, Done done, QObject *parent)
    : QObject{parent}
    , m_server{server}
    , m_done{std::move(done)}
    , m_sse{sse}
{
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] { fail(tr("The sign-in was not finished in the browser.")); });
    probe();
}

void McpSignIn::send(
    const QUrl &url,
    const QByteArray &method,
    const QByteArray &body,
    const QByteArray &type,
    Answer answer
)
{
    sdk::HttpRequest request{.url = url, .method = method, .headers = {}, .body = body, .timeout = kTimeout};
    request.headers.emplace_back("Accept", "application/json");
    if (!type.isEmpty()) {
        request.headers.emplace_back("Content-Type", type);
    }
    auto *reply = sdk::Http::send(request).release();
    reply->setParent(this);
    connect(reply, &sdk::HttpReply::finished, this, [reply, answer = std::move(answer)] {
        reply->deleteLater();
        answer(reply->status(), reply->headers(), reply->readAll(), reply->error());
    });
}

void McpSignIn::probe()
{
    // An sse stream never ends: its answer is read as it starts.
    sdk::HttpRequest
        request{.url = m_server, .method = m_sse ? "GET" : "POST", .headers = {}, .body = {}, .timeout = kTimeout};
    request.headers.emplace_back("Accept", m_sse ? "text/event-stream" : "application/json, text/event-stream");
    if (!m_sse) {
        request.headers.emplace_back("Content-Type", "application/json");
        request.body = R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18",)"
                       R"("capabilities":{},"clientInfo":{"name":"Kode","version":"1"}}})";
    }
    auto *reply = sdk::Http::send(request).release();
    reply->setParent(this);
    const auto answered{[this, reply] {
        disconnect(reply, nullptr, this, nullptr);
        reply->deleteLater();
        if (reply->status() == 0) {
            fail(reply->error().isEmpty() ? tr("The server could not be reached.") : reply->error());
            return;
        }
        QList<QUrl> candidates{protectedResourceUrls(m_server)};
        if (reply->status() == kUnauthorized) {
            const QString challenge{reply->headers().value(u"www-authenticate"_s).toString()};
            m_scope = authenticateParameter(challenge, u"scope"_s);
            if (const QString metadata{authenticateParameter(challenge, u"resource_metadata"_s)}; !metadata.isEmpty()) {
                candidates.prepend(QUrl{metadata});
            }
        }
        readResource(std::move(candidates));
    }};
    connect(reply, &sdk::HttpReply::responded, this, answered);
    connect(reply, &sdk::HttpReply::finished, this, answered);
}

void McpSignIn::readResource(QList<QUrl> candidates)
{
    if (candidates.isEmpty()) {
        // No protected resource metadata (the MCP's earlier authorization): the server's own.
        m_issuer = QUrl{originOf(m_server)};
        readAuthorizationServer(authorizationServerUrls(m_issuer));
        return;
    }
    const QUrl url{candidates.takeFirst()};
    send(
        url,
        "GET",
        {},
        {},
        [this, candidates](qint32 status, const QVariantMap &, const QByteArray &body, const QString &) {
            const QJsonObject metadata{objectOf(status, body)};
            if (metadata.value(u"authorization_servers"_s).toArray().isEmpty()) {
                readResource(candidates);
                return;
            }
            resourceRead(metadata);
        }
    );
}

void McpSignIn::resourceRead(const QJsonObject &metadata)
{
    m_issuer = QUrl{metadata.value(u"authorization_servers"_s).toArray().first().toString()};
    m_token.resource = metadata.value(u"resource"_s).toString(m_server.toString());
    if (m_scope.isEmpty()) {
        m_scope = metadata.value(u"scopes_supported"_s).toVariant().toStringList().join(u' ');
    }
    readAuthorizationServer(authorizationServerUrls(m_issuer));
}

void McpSignIn::readAuthorizationServer(QList<QUrl> candidates)
{
    if (candidates.isEmpty()) {
        // No metadata: the endpoints the MCP's earlier authorization names.
        const QString origin{originOf(m_issuer)};
        authorizationServerRead(QJsonObject{
            {u"authorization_endpoint"_s, origin + u"/authorize"_s},
            {u"token_endpoint"_s, origin + u"/token"_s},
            {u"registration_endpoint"_s, origin + u"/register"_s},
        });
        return;
    }
    const QUrl url{candidates.takeFirst()};
    send(
        url,
        "GET",
        {},
        {},
        [this, candidates](qint32 status, const QVariantMap &, const QByteArray &body, const QString &) {
            const QJsonObject metadata{objectOf(status, body)};
            if (metadata.value(u"authorization_endpoint"_s).toString().isEmpty()) {
                readAuthorizationServer(candidates);
                return;
            }
            authorizationServerRead(metadata);
        }
    );
}

void McpSignIn::authorizationServerRead(const QJsonObject &metadata)
{
    m_authorizationEndpoint = QUrl{metadata.value(u"authorization_endpoint"_s).toString()};
    m_token.tokenEndpoint = metadata.value(u"token_endpoint"_s).toString();
    m_registrationEndpoint = QUrl{metadata.value(u"registration_endpoint"_s).toString()};
    if (m_token.tokenEndpoint.isEmpty() || m_registrationEndpoint.isEmpty()) {
        fail(tr("The server's sign-in does not take new clients (no client registration)."));
        return;
    }
    registerClient();
}

void McpSignIn::registerClient()
{
    m_callback = std::make_unique<QTcpServer>();
    if (!m_callback->listen(QHostAddress::LocalHost)) {
        fail(m_callback->errorString());
        return;
    }
    m_redirect = u"http://127.0.0.1:%1/callback"_s.arg(m_callback->serverPort());
    connect(m_callback.get(), &QTcpServer::newConnection, this, [this] {
        QTcpSocket *const socket{m_callback->nextPendingConnection()};
        // Outlives the listening, which stops as the answer comes.
        socket->setParent(this);
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
            if (!socket->canReadLine()) {
                return;
            }
            const QByteArray line{socket->readLine().trimmed()};
            const bool ours{line.startsWith("GET /callback?") || line.startsWith("GET /callback ")};
            socket->write(
                ours ? page("200 OK", tr("Kode has your answer: you may close this tab.")) : page("404 Not Found", {})
            );
            socket->disconnectFromHost();
            if (ours) {
                callbackReceived(line);
            }
        });
    });
    const QJsonObject client{
        {u"client_name"_s, u"Kode"_s},
        {u"redirect_uris"_s, QJsonArray{m_redirect}},
        {u"grant_types"_s, QJsonArray{u"authorization_code"_s, u"refresh_token"_s}},
        {u"response_types"_s, QJsonArray{u"code"_s}},
        {u"token_endpoint_auth_method"_s, u"none"_s},
    };
    send(
        m_registrationEndpoint,
        "POST",
        QJsonDocument{client}.toJson(QJsonDocument::Compact),
        "application/json",
        [this](qint32 status, const QVariantMap &, const QByteArray &body, const QString &error) {
            const QJsonObject answer{QJsonDocument::fromJson(body).object()};
            m_token.clientId = answer.value(u"client_id"_s).toString();
            m_token.clientSecret = answer.value(u"client_secret"_s).toString();
            if ((status != kOk && status != kCreated) || m_token.clientId.isEmpty()) {
                fail(
                    error.isEmpty() ? tr("Kode could not register with the server's sign-in (HTTP %1).").arg(status)
                                    : error
                );
                return;
            }
            authorize();
        }
    );
}

void McpSignIn::authorize()
{
    m_verifier = randomToken();
    m_state = randomToken();
    const QUrl url{withQuery(
        m_authorizationEndpoint,
        {
            {u"response_type"_s, u"code"_s},
            {u"client_id"_s, m_token.clientId},
            {u"redirect_uri"_s, m_redirect},
            {u"code_challenge"_s, QString::fromLatin1(pkceChallenge(m_verifier))},
            {u"code_challenge_method"_s, u"S256"_s},
            {u"state"_s, QString::fromLatin1(m_state)},
            {u"scope"_s, m_scope},
            {u"resource"_s, m_token.resource},
        }
    )};
    if (!QDesktopServices::openUrl(url)) {
        fail(tr("The browser could not be opened."));
        return;
    }
    m_timeout.start(kConsentTime);
}

void McpSignIn::callbackReceived(const QByteArray &requestLine)
{
    const QList<QByteArray> parts{requestLine.split(' ')};
    const QUrlQuery query{QUrl{u"http://127.0.0.1"_s + QString::fromLatin1(parts.value(1))}};
    if (query.queryItemValue(u"state"_s, QUrl::FullyDecoded) != QString::fromLatin1(m_state)) {
        return;
    }
    m_timeout.stop();
    m_callback->close();
    if (const QString error{query.queryItemValue(u"error"_s, QUrl::FullyDecoded)}; !error.isEmpty()) {
        const QString description{query.queryItemValue(u"error_description"_s, QUrl::FullyDecoded)};
        fail(description.isEmpty() ? error : description);
        return;
    }
    exchange(query.queryItemValue(u"code"_s, QUrl::FullyDecoded));
}

void McpSignIn::exchange(const QString &code)
{
    const QByteArray body{formBody({
        {u"grant_type"_s, u"authorization_code"_s},
        {u"code"_s, code},
        {u"redirect_uri"_s, m_redirect},
        {u"client_id"_s, m_token.clientId},
        {u"client_secret"_s, m_token.clientSecret},
        {u"code_verifier"_s, QString::fromLatin1(m_verifier)},
        {u"resource"_s, m_token.resource},
    })};
    send(
        QUrl{m_token.tokenEndpoint},
        "POST",
        body,
        "application/x-www-form-urlencoded",
        [this](qint32 status, const QVariantMap &, const QByteArray &answer, const QString &error) {
            const std::optional<McpToken> token{
                status == kOk ? tokenFromAnswer(answer, m_token, QDateTime::currentMSecsSinceEpoch()) : std::nullopt
            };
            if (!token) {
                const QString reason{QJsonDocument::fromJson(answer).object().value(u"error_description"_s).toString()};
                fail(
                    !error.isEmpty()    ? error
                    : !reason.isEmpty() ? reason
                                        : tr("The server's sign-in gave no token (HTTP %1).").arg(status)
                );
                return;
            }
            if (m_done) {
                std::exchange(m_done, {})(*token);
            }
        }
    );
}

void McpSignIn::fail(const QString &error)
{
    m_timeout.stop();
    if (m_callback) {
        m_callback->close();
    }
    if (m_done) {
        std::exchange(m_done, {})(std::unexpected{error});
    }
}

} // namespace kode::plugins::agents
