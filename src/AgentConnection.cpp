#include "AgentConnection.h"

#include "ClientFiles.h"

#include "Chat.h"

#include <Kode/Sdk/JsonRpc.h>
#include <Kode/Sdk/Process.h>

#include <QFileInfo>
#include <QJsonArray>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

// The ACP's version Kode speaks.
constexpr qint32 kProtocolVersion{1};
constexpr qint64 kMethodNotFound{-32601};

QJsonObject objectOf(const QVariant &value)
{
    return QJsonValue::fromVariant(value).toObject();
}

} // namespace

AgentConnection::AgentConnection(AgentConfig agent, const QUrl &folder, QObject *parent)
    : QObject{parent}
    , m_process{std::make_unique<sdk::Process>()}
    , m_rpc{std::make_unique<sdk::JsonRpc>()}
    , m_agent{std::move(agent)}
{
    m_process->setFolder(folder);
    if (folder.scheme() == u"ssh"_s) {
        // On a host: the program by name on its PATH, this Mac's folders meaning nothing there.
        const HostCommand command{withEnvironment(
            QFileInfo{m_agent.executable}.fileName(),
            splitArguments(m_agent.arguments),
            environmentChanges(m_agent.environment)
        )};
        m_process->setProgram(command.program);
        m_process->setArguments(command.arguments);
    } else {
        m_process->setProgram(m_agent.executable);
        m_process->setArguments(splitArguments(m_agent.arguments));
        m_process->setEnvironment(environmentChanges(m_agent.environment));
    }
    m_rpc->setFraming(sdk::JsonRpc::Lines);
    m_rpc->setProcess(m_process.get());
    connect(m_rpc.get(), &sdk::JsonRpc::notified, this, &AgentConnection::notified);
    connect(m_rpc.get(), &sdk::JsonRpc::requested, this, &AgentConnection::requested);
    connect(m_process.get(), &sdk::Process::finished, this, &AgentConnection::processFinished);
    m_process->start();

    const QJsonObject params{
        {u"protocolVersion"_s, kProtocolVersion},
        {u"clientCapabilities"_s,
         QJsonObject{
             {u"fs"_s, QJsonObject{{u"readTextFile"_s, true}, {u"writeTextFile"_s, true}}},
             {u"terminal"_s, true},
         }},
        {u"clientInfo"_s, QJsonObject{{u"name"_s, u"kode"_s}, {u"title"_s, u"Kode"_s}, {u"version"_s, u"1"_s}}},
    };
    m_rpc->request(u"initialize"_s, params, this, [this](std::expected<QJsonValue, sdk::JsonRpc::Error> answer) {
        if (!answer) {
            fail(answer.error().message);
            return;
        }
        initialized(answer->toObject());
    });
}

AgentConnection::~AgentConnection() = default;

void AgentConnection::attach(const QString &sessionId, Chat *chat)
{
    m_chats.insert(sessionId, chat);
}

void AgentConnection::detach(const QString &sessionId)
{
    m_chats.remove(sessionId);
}

void AgentConnection::initialized(const QJsonObject &result)
{
    const qint32 version{result.value(u"protocolVersion"_s).toInt()};
    if (version != kProtocolVersion) {
        fail(tr("The agent speaks the ACP's version %1; Kode speaks %2.").arg(version).arg(kProtocolVersion));
        return;
    }
    const QJsonObject capabilities{result.value(u"agentCapabilities"_s).toObject()};
    m_canLoad = capabilities.value(u"loadSession"_s).toBool();
    m_embedsContext = capabilities.value(u"promptCapabilities"_s).toObject().value(u"embeddedContext"_s).toBool();
    for (const auto &value : result.value(u"authMethods"_s).toArray()) {
        const QJsonObject method{value.toObject()};
        // A terminal sign-in is the client's to run: not offered (no auth.terminal).
        if (method.value(u"type"_s).toString(u"agent"_s) != u"agent"_s) {
            continue;
        }
        m_authMethods.append(QVariantMap{
            {u"id"_s, method.value(u"id"_s).toString()},
            {u"name"_s, method.value(u"name"_s).toString()},
            {u"description"_s, method.value(u"description"_s).toString()},
        });
    }
    m_state = State::Ready;
    emit stateChanged();
}

void AgentConnection::requested(const QVariant &id, const QString &method, const QVariant &params)
{
    const QJsonObject request{objectOf(params)};
    Chat *const chat{m_chats.value(request.value(u"sessionId"_s).toString())};
    if (method == u"session/request_permission"_s && chat != nullptr) {
        chat->permissionRequested(id, request);
        return;
    }
    if ((method.startsWith(u"fs/"_s) || method.startsWith(u"terminal/"_s)) && chat != nullptr) {
        chat->clientRequest(id, method, request);
        return;
    }
    m_rpc->respondError(QJsonValue::fromVariant(id), kMethodNotFound, tr("Kode does not answer %1 yet.").arg(method));
}

void AgentConnection::notified(const QString &method, const QVariant &params)
{
    if (method != u"session/update"_s) {
        return;
    }
    const QJsonObject notification{objectOf(params)};
    if (Chat *const chat{m_chats.value(notification.value(u"sessionId"_s).toString())}; chat != nullptr) {
        chat->sessionUpdate(notification.value(u"update"_s).toObject());
    }
}

void AgentConnection::processFinished()
{
    QString why{m_process->error()};
    const QString errors{m_process->errorText().trimmed()};
    if (!errors.isEmpty()) {
        why += (why.isEmpty() ? QString{} : u"\n"_s) + errors.section(u'\n', -6);
    }
    fail(why.isEmpty() ? tr("%1 ended.").arg(m_agent.name) : why);
}

void AgentConnection::fail(const QString &error)
{
    if (m_state == State::Failed) {
        return;
    }
    m_state = State::Failed;
    m_error = error;
    emit stateChanged();
}

} // namespace kode::plugins::agents
