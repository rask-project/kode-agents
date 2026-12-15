#include "McpTokens.h"

#include "McpAuth.h"

#include <Kode/Sdk/Http.h>
#include <Kode/Sdk/Secrets.h>

#include <QDateTime>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

constexpr auto kPlugin = "agents";
constexpr double kTimeout{30};

std::optional<McpToken> storedToken(const QString &server)
{
    return tokenFromJson(sdk::Secrets::read(QString::fromLatin1(kPlugin), oauthKey(server)).value_or(QString{}));
}

} // namespace

McpTokens &McpTokens::instance()
{
    static McpTokens tokens;
    return tokens;
}

void McpTokens::refresh(
    const QList<McpServer> &servers,
    QObject *context,
    std::function<void(const QStringList &failed)> done
)
{
    const qint64 now{QDateTime::currentMSecsSinceEpoch()};
    QSet<QString> due;
    for (const McpServer &server : servers) {
        if (server.type == u"stdio"_s || server.name.isEmpty()) {
            continue;
        }
        if (const std::optional<McpToken> token{storedToken(server.name)}; token && needsRefresh(*token, now)) {
            due.insert(server.name);
        }
    }
    if (due.isEmpty()) {
        done({});
        return;
    }
    McpTokens &tokens{instance()};
    tokens.m_waiting.append({.context = context, .done = std::move(done), .servers = due, .failed = {}});
    for (const QString &server : std::as_const(due)) {
        if (!tokens.m_running.contains(server)) {
            tokens.start(server);
        }
    }
}

void McpTokens::start(const QString &server)
{
    const std::optional<McpToken> token{storedToken(server)};
    if (!token) {
        finish(server, false);
        return;
    }
    m_running.insert(server);
    auto *reply =
        sdk::Http::send(
            sdk::HttpRequest{
                .url = QUrl{token->tokenEndpoint},
                .method = "POST",
                .headers = {{"Content-Type", "application/x-www-form-urlencoded"}, {"Accept", "application/json"}},
                .body = formBody({
                    {u"grant_type"_s, u"refresh_token"_s},
                    {u"refresh_token"_s, token->refreshToken},
                    {u"client_id"_s, token->clientId},
                    {u"client_secret"_s, token->clientSecret},
                    {u"resource"_s, token->resource},
                }),
                .timeout = kTimeout,
            }
        )
            .release();
    reply->setParent(this);
    connect(reply, &sdk::HttpReply::finished, this, [this, reply, server, base = *token] {
        reply->deleteLater();
        const bool answered{reply->error().isEmpty() && reply->status() == 200};
        const std::optional<McpToken> renewed{
            answered ? tokenFromAnswer(reply->readAll(), base, QDateTime::currentMSecsSinceEpoch()) : std::nullopt
        };
        const bool stored{
            renewed && sdk::Secrets::store(QString::fromLatin1(kPlugin), oauthKey(server), tokenToJson(*renewed))
        };
        finish(server, stored);
    });
}

void McpTokens::finish(const QString &server, bool renewed)
{
    m_running.remove(server);
    QList<Waiting> ready;
    for (Waiting &waiting : m_waiting) {
        if (waiting.servers.remove(server) && !renewed) {
            waiting.failed.append(server);
        }
    }
    const auto settled{std::ranges::stable_partition(m_waiting, [](const Waiting &waiting) {
        return !waiting.servers.isEmpty();
    })};
    std::ranges::move(settled, std::back_inserter(ready));
    m_waiting.erase(settled.begin(), settled.end());
    for (const Waiting &waiting : std::as_const(ready)) {
        if (!waiting.context.isNull()) {
            waiting.done(waiting.failed);
        }
    }
}

} // namespace kode::plugins::agents
