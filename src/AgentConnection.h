#pragma once

#include "AgentConfig.h"

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QVariant>

#include <memory>

namespace kode::sdk
{
class JsonRpc;
class Process;
} // namespace kode::sdk

namespace kode::plugins::agents
{

class Chat;

// One agent's process for a folder (docs/AGENTS.md, stage A2), shared by its
// sessions: started where the folder is, JSON-RPC a line at a time on its
// stdio, `initialize` once; each session's updates and requests handed to
// its Chat by session id.
class AgentConnection : public QObject
{
    Q_OBJECT
public:
    enum class State : quint8 {
        Starting,
        Ready,
        Failed
    };

    AgentConnection(AgentConfig agent, const QUrl &folder, QObject *parent = nullptr);
    ~AgentConnection() override;
    AgentConnection(const AgentConnection &) = delete;
    AgentConnection &operator=(const AgentConnection &) = delete;
    AgentConnection(AgentConnection &&) = delete;
    AgentConnection &operator=(AgentConnection &&) = delete;

    [[nodiscard]] const AgentConfig &agent() const noexcept { return m_agent; }
    [[nodiscard]] State state() const noexcept { return m_state; }
    [[nodiscard]] QString error() const { return m_error; }
    [[nodiscard]] bool canLoad() const noexcept { return m_canLoad; }
    // It takes files' text in a prompt (promptCapabilities.embeddedContext).
    [[nodiscard]] bool embedsContext() const noexcept { return m_embedsContext; }
    // The ways the agent offers to sign in: each {id, name, description}.
    [[nodiscard]] QVariantList authMethods() const { return m_authMethods; }
    // While Ready (its process running).
    [[nodiscard]] sdk::JsonRpc *rpc() const noexcept { return m_rpc.get(); }

    // A session's updates and requests go to `chat` from now on.
    void attach(const QString &sessionId, Chat *chat);
    void detach(const QString &sessionId);

signals:
    // Ready or Failed.
    void stateChanged();

private:
    void initialized(const QJsonObject &result);
    void requested(const QVariant &id, const QString &method, const QVariant &params);
    void notified(const QString &method, const QVariant &params);
    void processFinished();
    void fail(const QString &error);

    std::unique_ptr<sdk::Process> m_process;
    std::unique_ptr<sdk::JsonRpc> m_rpc;
    QHash<QString, QPointer<Chat>> m_chats;
    QVariantList m_authMethods;
    AgentConfig m_agent;
    QString m_error;
    State m_state{State::Starting};
    bool m_canLoad{false};
    bool m_embedsContext{false};
};

} // namespace kode::plugins::agents
