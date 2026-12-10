#pragma once

#include "AgentConfig.h"
#include "BinaryInstall.h"
#include "SignIn.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QVariant>

#include <expected>
#include <functional>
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
    // sessionCapabilities (docs/AGENTS.md, stage A5).
    [[nodiscard]] bool canList() const noexcept { return m_canList; }
    [[nodiscard]] bool canDelete() const noexcept { return m_canDelete; }
    [[nodiscard]] bool canResume() const noexcept { return m_canResume; }
    [[nodiscard]] bool canClose() const noexcept { return m_canClose; }
    [[nodiscard]] bool canSetTitle() const noexcept { return m_canSetTitle; }
    [[nodiscard]] bool takesSystemPrompt() const noexcept { return m_takesSystemPrompt; }
    // It takes files' text in a prompt (promptCapabilities.embeddedContext).
    [[nodiscard]] bool embedsContext() const noexcept { return m_embedsContext; }
    // It takes images and audio in a prompt (promptCapabilities.image, .audio: A8).
    [[nodiscard]] bool takesImages() const noexcept { return m_takesImages; }
    [[nodiscard]] bool takesAudio() const noexcept { return m_takesAudio; }
    // It takes MCP servers over http, sse (mcpCapabilities: A9); stdio ones always.
    [[nodiscard]] bool takesHttpMcp() const noexcept { return m_takesHttpMcp; }
    [[nodiscard]] bool takesSseMcp() const noexcept { return m_takesSseMcp; }
    // The ways the agent offers to sign in: each {id, name, description, terminal, args, env}.
    [[nodiscard]] QVariantList authMethods() const { return m_authMethods; }
    // auth/status's state (A6), empty while the agent does not tell it, and the account in use.
    [[nodiscard]] QString authState() const { return m_auth.state; }
    [[nodiscard]] QString account() const { return m_auth.account; }
    [[nodiscard]] bool canLogout() const noexcept { return m_canLogout; }
    // A sign-in the client runs in a terminal.
    [[nodiscard]] bool isTerminalMethod(const QString &methodId) const;
    // While Ready (its process running).
    [[nodiscard]] sdk::JsonRpc *rpc() const noexcept { return m_rpc.get(); }

    // A session's updates and requests go to `chat` from now on.
    void attach(const QString &sessionId, Chat *chat);
    void detach(const QString &sessionId);
    // `chat` asks for its session (A7: an elicitation of a request, not of a session, goes to it).
    void opening(Chat *chat, bool asking);

    // `done` once the agent is Ready or Failed (now if it is), while `context` lives.
    void whenSettled(const QObject *context, std::function<void()> done);
    // The agent's way `methodId` run in Terminal: its program with the method's arguments and
    // environment, where the folder is; or why not.
    [[nodiscard]] std::expected<void, QString> signInInTerminal(const QString &methodId) const;
    // The agent's way `methodId` (`authenticate`), then its status asked again.
    void authenticate(
        const QString &methodId,
        const QObject *context,
        std::function<void(std::expected<void, QString>)> done
    );
    // auth/status asked again, where the agent tells it.
    void refreshAuthStatus();
    // An agent that does not tell its sign-in reads it as it starts: a sign-in then needs a new
    // process, this one kept only by the tabs on it.
    [[nodiscard]] bool tellsAuthStatus() const noexcept { return m_tellsAuthStatus; }
    void retire() noexcept { m_retired = true; }
    [[nodiscard]] bool retired() const noexcept { return m_retired; }
    // Signed out (`logout`), then its status asked again; to `done` with why not, if not.
    void logout(const QObject *context, std::function<void(QString)> done);
    // The agent's sessions in `cwd` (session/list, page after page up to a bound), or why
    // not, to `done` while `context` lives; nothing when it does not list them.
    using Listed = std::function<void(std::expected<QJsonArray, QString>)>;
    void listSessions(const QString &cwd, const QObject *context, Listed done);

signals:
    // Ready or Failed.
    void stateChanged();
    void authChanged();

private:
    [[nodiscard]] Chat *chatOf(const QJsonObject &request) const;
    void initialized(const QJsonObject &result);
    void requested(const QVariant &id, const QString &method, const QVariant &params);
    void notified(const QString &method, const QVariant &params);
    void start();
    void install(Agent entry, bool buildArguments);
    // A runner (npx, uvx) that did not start replaced by the binary build: whether it was.
    bool installInstead();
    [[nodiscard]] QString program() const;
    void processFinished();
    void fail(const QString &error);
    void settle();
    void setAuth(AuthStatus auth);
    void listPage(const QString &cwd, const QString &cursor, QJsonArray listed, const QObject *context, Listed done);

    std::unique_ptr<sdk::Process> m_process;
    std::unique_ptr<sdk::JsonRpc> m_rpc;
    std::unique_ptr<BinaryInstall> m_install;
    QHash<QString, QPointer<Chat>> m_chats;
    QList<QPointer<Chat>> m_opening;
    QList<std::pair<QPointer<const QObject>, std::function<void()>>> m_settled;
    QVariantList m_authMethods;
    AgentConfig m_agent;
    AuthStatus m_auth;
    QUrl m_folder;
    QString m_error;
    // Which start an answer belongs to: an install restarts it.
    quint32 m_run{0};
    State m_state{State::Starting};
    bool m_started{false};
    bool m_retired{false};
    bool m_canLoad{false};
    bool m_canList{false};
    bool m_canDelete{false};
    bool m_canResume{false};
    bool m_canClose{false};
    bool m_canSetTitle{false};
    bool m_takesSystemPrompt{false};
    bool m_tellsAuthStatus{false};
    bool m_canLogout{false};
    bool m_embedsContext{false};
    bool m_takesImages{false};
    bool m_takesAudio{false};
    bool m_takesHttpMcp{false};
    bool m_takesSseMcp{false};
};

} // namespace kode::plugins::agents
