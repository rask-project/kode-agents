#pragma once

#include "McpAuth.h"

#include <QObject>
#include <QTcpServer>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

#include <expected>
#include <functional>
#include <memory>

namespace kode::plugins::agents
{

// One OAuth sign-in to an http or sse MCP server, as the MCP's authorization asks
// (docs/AGENTS.md, A9): its protected resource's and authorization server's metadata, a
// client registered for Kode, the browser for the user's consent (PKCE, back to a port on
// 127.0.0.1), then the token. Destroying it cancels it.
class McpSignIn : public QObject
{
    Q_OBJECT
public:
    using Done = std::function<void(std::expected<McpToken, QString>)>;

    McpSignIn(const QUrl &server, bool sse, Done done, QObject *parent = nullptr);

private:
    using Answer =
        std::function<void(qint32 status, const QVariantMap &headers, const QByteArray &body, const QString &error)>;

    void send(const QUrl &url, const QByteArray &method, const QByteArray &body, const QByteArray &type, Answer answer);
    void probe();
    void readResource(QList<QUrl> candidates);
    void resourceRead(const QJsonObject &metadata);
    void readAuthorizationServer(QList<QUrl> candidates);
    void authorizationServerRead(const QJsonObject &metadata);
    void registerClient();
    void authorize();
    void callbackReceived(const QByteArray &requestLine);
    void exchange(const QString &code);
    void fail(const QString &error);

    QUrl m_server;
    QUrl m_resourceMetadata;
    QUrl m_issuer;
    QUrl m_authorizationEndpoint;
    QUrl m_registrationEndpoint;
    QByteArray m_verifier;
    QByteArray m_state;
    QString m_scope;
    QString m_redirect;
    McpToken m_token;
    Done m_done;
    std::unique_ptr<QTcpServer> m_callback;
    QTimer m_timeout;
    bool m_sse{false};
};

} // namespace kode::plugins::agents
