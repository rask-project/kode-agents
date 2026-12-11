#include "AgentConnection.h"

#include "ClientFiles.h"

#include "Chat.h"

#include <Kode/Sdk/JsonRpc.h>
#include <Kode/Sdk/Process.h>
#include <Kode/Sdk/Workspace.h>

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryFile>

#include <algorithm>
#include <ranges>

#include <utility>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

// The ACP's version Kode speaks.
constexpr qint32 kProtocolVersion{1};
constexpr qint64 kMethodNotFound{-32601};
// The past sessions listed at most: the picker shows the newest.
constexpr qsizetype kListedAtMost{50};

// A capability given as an object ({} or with fields); omitted or null: not offered.
bool offers(const QJsonObject &capabilities, const QString &name)
{
    return capabilities.value(name).isObject();
}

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
    , m_folder{folder}
{
    m_process->setFolder(folder);
    m_rpc->setFraming(sdk::JsonRpc::Lines);
    m_rpc->setProcess(m_process.get());
    connect(m_rpc.get(), &sdk::JsonRpc::notified, this, &AgentConnection::notified);
    connect(m_rpc.get(), &sdk::JsonRpc::requested, this, &AgentConnection::requested);
    connect(m_process.get(), &sdk::Process::finished, this, &AgentConnection::processFinished);
    connect(m_process.get(), &sdk::Process::started, this, [this] { m_started = true; });
    if (!m_agent.download) {
        start();
        return;
    }
    // A binary distribution (A15): the registry's build for where it runs, downloaded first.
    std::optional<Agent> entry{cachedAgent(m_agent.templateId)};
    if (!entry) {
        QMetaObject::invokeMethod(
            this,
            [this] { fail(tr("%1 is not in the agent registry: refresh it in Settings.").arg(m_agent.name)); },
            Qt::QueuedConnection
        );
        return;
    }
    install(std::move(*entry), false);
}

void AgentConnection::install(Agent entry, bool buildArguments)
{
    entry.name = m_agent.name;
    m_agent.download = true;
    m_install = std::make_unique<BinaryInstall>(
        std::move(entry),
        m_folder,
        [this, buildArguments](std::expected<BinaryInstall::Installed, QString> installed) {
            // Called from its own event: gone once it returns.
            m_install.release()->deleteLater();
            if (!installed) {
                fail(installed.error());
                return;
            }
            m_agent.executable = installed->program;
            if (buildArguments) {
                m_agent.arguments = joinArguments(installed->arguments);
                m_agent.environment = installed->environment;
            }
            start();
        },
        this
    );
}

bool AgentConnection::installInstead()
{
    // npx or uvx missing where it runs (it did not start; on a host, `env` found no such program:
    // 127): the registry's binary build of the same agent, if it has one.
    constexpr qint32 notFound{127};
    const QString runner{QFileInfo{m_agent.executable}.fileName()};
    const bool missing{!m_started || m_process->exitCode() == notFound};
    if (!missing || m_state != State::Starting || m_agent.download || (runner != u"npx"_s && runner != u"uvx"_s)) {
        return false;
    }
    std::optional<Agent> entry{cachedAgent(m_agent.templateId)};
    if (!entry || entry->binaries.isEmpty()) {
        return false;
    }
    ++m_run;
    install(std::move(*entry), true);
    return true;
}

QString AgentConnection::program() const
{
    // On a host: the program by name on its PATH, this Mac's folders meaning nothing there; a
    // downloaded one by its path there.
    return m_folder.scheme() == u"ssh"_s && !m_agent.download ? QFileInfo{m_agent.executable}.fileName()
                                                              : m_agent.executable;
}

void AgentConnection::start()
{
    if (m_folder.scheme() == u"ssh"_s) {
        const HostCommand command{
            withEnvironment(program(), splitArguments(m_agent.arguments), environmentChanges(m_agent.environment))
        };
        m_process->setProgram(command.program);
        m_process->setArguments(command.arguments);
    } else {
        m_process->setProgram(m_agent.executable);
        m_process->setArguments(splitArguments(m_agent.arguments));
        m_process->setEnvironment(environmentChanges(m_agent.environment));
    }
    m_process->start();

    const quint32 run{m_run};
    const QJsonObject params{
        {u"protocolVersion"_s, kProtocolVersion},
        {u"clientCapabilities"_s,
         QJsonObject{
             {u"fs"_s, QJsonObject{{u"readTextFile"_s, true}, {u"writeTextFile"_s, true}}},
             {u"terminal"_s, true},
             {u"auth"_s, QJsonObject{{u"terminal"_s, true}}},
             {u"elicitation"_s, QJsonObject{{u"form"_s, QJsonObject{}}, {u"url"_s, QJsonObject{}}}},
             // A10: plans by id, notices, compaction, subagents as sessions of their own.
             {u"plan"_s, QJsonObject{}},
             {u"session"_s, QJsonObject{{u"notices"_s, QJsonObject{}}, {u"compaction"_s, QJsonObject{}}}},
             {u"subagents"_s, QJsonObject{}},
         }},
        {u"clientInfo"_s, QJsonObject{{u"name"_s, u"kode"_s}, {u"title"_s, u"Kode"_s}, {u"version"_s, u"1"_s}}},
    };
    m_rpc->request(u"initialize"_s, params, this, [this, run](std::expected<QJsonValue, sdk::JsonRpc::Error> answer) {
        if (run != m_run || m_install != nullptr) {
            return;
        }
        if (!answer) {
            if (!installInstead()) {
                fail(answer.error().message);
            }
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

void AgentConnection::opening(Chat *chat, bool asking)
{
    m_opening.removeIf([chat](const QPointer<Chat> &waiting) { return waiting.isNull() || waiting == chat; });
    if (asking) {
        m_opening.append(chat);
    }
}

Chat *AgentConnection::chatOf(const QJsonObject &request) const
{
    if (const QString sessionId{request.value(u"sessionId"_s).toString()}; !sessionId.isEmpty()) {
        return m_chats.value(sessionId);
    }
    // Of a request: the chat opening its session, else one already open.
    for (const QPointer<Chat> &waiting : m_opening | std::views::reverse) {
        if (!waiting.isNull()) {
            return waiting;
        }
    }
    const auto open{std::ranges::find_if(m_chats, [](const QPointer<Chat> &chat) { return !chat.isNull(); })};
    return open == m_chats.end() ? nullptr : open->data();
}

bool AgentConnection::isTerminalMethod(const QString &methodId) const
{
    return std::ranges::any_of(m_authMethods, [&methodId](const QVariant &method) {
        const QVariantMap map{method.toMap()};
        return map.value(u"id"_s).toString() == methodId && map.value(u"terminal"_s).toBool();
    });
}

std::expected<void, QString> AgentConnection::signInInTerminal(const QString &methodId) const
{
    const auto found{std::ranges::find_if(m_authMethods, [&methodId](const QVariant &method) {
        return method.toMap().value(u"id"_s).toString() == methodId;
    })};
    if (found == m_authMethods.end()) {
        return std::unexpected{tr("%1 has no such way to sign in.").arg(m_agent.name)};
    }
    const QVariantMap method{found->toMap()};
    const bool remote{m_folder.scheme() == u"ssh"_s};
    QVariantMap environment{environmentChanges(m_agent.environment)};
    environment.insert(method.value(u"env"_s).toMap());
    TerminalCommand command{
        .folder = folderPath(m_folder),
        .destination = {},
        .port = {},
        .program = program(),
        .arguments = splitArguments(m_agent.arguments) + method.value(u"args"_s).toStringList(),
        .environment = environment,
        .title = tr("Sign in to %1 (%2). When it is done, go back to Kode and press Continue.")
                     .arg(m_agent.name, method.value(u"name"_s).toString()),
        .doneText = tr("Done: go back to Kode and press Continue."),
        .closeText = tr("Press Return to close."),
    };
    if (remote) {
        command.destination =
            m_folder.userName().isEmpty() ? m_folder.host() : m_folder.userName() + u'@' + m_folder.host();
        command.port = m_folder.port() > 0 ? QString::number(m_folder.port()) : QString{};
    }
    QTemporaryFile script{QDir::tempPath() + u"/kode-sign-in-XXXXXX.command"_s};
    script.setAutoRemove(false);
    if (!script.open() || script.write(signInScript(command).toUtf8()) < 0 ||
        !script.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner)) {
        return std::unexpected{script.errorString()};
    }
    script.close();
    // In a tab of Konsoll's terminal, in Kode, where that plugin is installed and on.
    if (sdk::Workspace *const workspace{sdk::Workspace::shared()};
        workspace != nullptr && workspace->runCommand(u"konsoll.run"_s, QUrl::fromLocalFile(script.fileName()))) {
        return {};
    }
    if (!QProcess::startDetached(u"/usr/bin/open"_s, {u"-a"_s, u"Terminal"_s, script.fileName()})) {
        QFile::remove(script.fileName());
        return std::unexpected{tr("Terminal did not open.")};
    }
    return {};
}

void AgentConnection::authenticate(
    const QString &methodId,
    const QObject *context,
    std::function<void(std::expected<void, QString>)> done
)
{
    if (m_state != State::Ready) {
        return;
    }
    m_rpc->request(
        u"authenticate"_s,
        QJsonObject{{u"methodId"_s, methodId}},
        context,
        [this, done = std::move(done)](const std::expected<QJsonValue, sdk::JsonRpc::Error> &answer) {
            refreshAuthStatus();
            if (!answer) {
                done(std::unexpected{answer.error().message});
                return;
            }
            done({});
        }
    );
}

void AgentConnection::refreshAuthStatus()
{
    if (m_state != State::Ready || !m_tellsAuthStatus) {
        return;
    }
    m_rpc->request(
        u"auth/status"_s,
        QJsonObject{},
        this,
        [this](const std::expected<QJsonValue, sdk::JsonRpc::Error> &answer) {
            if (answer) {
                setAuth(authStatusFrom(answer->toObject()));
            }
        }
    );
}

void AgentConnection::logout(const QObject *context, std::function<void(QString)> done)
{
    if (m_state != State::Ready || !m_canLogout) {
        return;
    }
    m_rpc->request(
        u"logout"_s,
        QJsonObject{},
        context,
        [this, done = std::move(done)](const std::expected<QJsonValue, sdk::JsonRpc::Error> &answer) {
            refreshAuthStatus();
            done(answer ? QString{} : answer.error().message);
        }
    );
}

void AgentConnection::setAuth(AuthStatus auth)
{
    if (auth == m_auth) {
        return;
    }
    m_auth = std::move(auth);
    emit authChanged();
}

void AgentConnection::whenSettled(const QObject *context, std::function<void()> done)
{
    if (m_state != State::Starting) {
        done();
        return;
    }
    m_settled.emplace_back(context, std::move(done));
}

void AgentConnection::settle()
{
    const auto settled{std::exchange(m_settled, {})};
    for (const auto &[context, done] : settled) {
        if (context != nullptr) {
            done();
        }
    }
}

void AgentConnection::listSessions(const QString &cwd, const QObject *context, Listed done)
{
    if (m_state != State::Ready || !m_canList) {
        return;
    }
    listPage(cwd, {}, {}, context, std::move(done));
}

void AgentConnection::listPage(
    const QString &cwd,
    const QString &cursor,
    QJsonArray listed,
    const QObject *context,
    Listed done
)
{
    QJsonObject params{{u"cwd"_s, cwd}};
    if (!cursor.isEmpty()) {
        params.insert(u"cursor"_s, cursor);
    }
    m_rpc->request(
        u"session/list"_s,
        params,
        context,
        [this, cwd, listed = std::move(listed), context, done = std::move(done)](
            std::expected<QJsonValue, sdk::JsonRpc::Error> answer
        ) mutable {
            if (!answer) {
                done(std::unexpected{answer.error().message});
                return;
            }
            const QJsonObject result{answer->toObject()};
            for (const auto &session : result.value(u"sessions"_s).toArray()) {
                listed.append(session);
            }
            const QString next{result.value(u"nextCursor"_s).toString()};
            if (next.isEmpty() || listed.size() >= kListedAtMost || m_state != State::Ready) {
                done(std::move(listed));
                return;
            }
            listPage(cwd, next, std::move(listed), context, std::move(done));
        }
    );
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
    const QJsonObject prompts{capabilities.value(u"promptCapabilities"_s).toObject()};
    m_embedsContext = prompts.value(u"embeddedContext"_s).toBool();
    m_takesImages = prompts.value(u"image"_s).toBool();
    m_takesAudio = prompts.value(u"audio"_s).toBool();
    const QJsonObject mcp{capabilities.value(u"mcpCapabilities"_s).toObject()};
    m_takesHttpMcp = mcp.value(u"http"_s).toBool();
    m_takesSseMcp = mcp.value(u"sse"_s).toBool();
    const QJsonObject sessions{capabilities.value(u"sessionCapabilities"_s).toObject()};
    m_canList = offers(sessions, u"list"_s);
    m_canDelete = offers(sessions, u"delete"_s);
    m_canResume = offers(sessions, u"resume"_s);
    m_canClose = offers(sessions, u"close"_s);
    m_canSetTitle = offers(sessions, u"title"_s);
    m_takesSystemPrompt = offers(sessions, u"systemPrompt"_s);
    m_authMethods = authMethodsFrom(result.value(u"authMethods"_s).toArray());
    const QJsonObject auth{capabilities.value(u"auth"_s).toObject()};
    m_tellsAuthStatus = offers(auth, u"status"_s);
    m_canLogout = offers(auth, u"logout"_s);
    m_state = State::Ready;
    emit stateChanged();
    settle();
    refreshAuthStatus();
}

void AgentConnection::requested(const QVariant &id, const QString &method, const QVariant &params)
{
    const QJsonObject request{objectOf(params)};
    Chat *const chat{chatOf(request)};
    if (method == u"elicitation/create"_s) {
        if (chat == nullptr) {
            m_rpc->respond(QJsonValue::fromVariant(id), QJsonObject{{u"action"_s, u"cancel"_s}});
            return;
        }
        chat->elicitationRequested(id, request);
        return;
    }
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
    if (method == u"auth/status_update"_s) {
        setAuth(authStatusFrom(objectOf(params)));
        return;
    }
    if (method == u"$/cancel_request"_s) {
        const QVariant requestId{objectOf(params).value(u"requestId"_s).toVariant()};
        std::ignore = std::ranges::any_of(m_chats, [&requestId](const QPointer<Chat> &chat) {
            return !chat.isNull() && chat->requestCancelled(requestId);
        });
        return;
    }
    if (method == u"elicitation/complete"_s) {
        const QString elicitationId{objectOf(params).value(u"elicitationId"_s).toString()};
        std::ranges::for_each(m_chats, [&elicitationId](const QPointer<Chat> &chat) {
            if (!chat.isNull()) {
                chat->elicitationCompleted(elicitationId);
            }
        });
        return;
    }
    if (method != u"session/update"_s) {
        return;
    }
    const QJsonObject notification{objectOf(params)};
    const QString sessionId{notification.value(u"sessionId"_s).toString()};
    if (Chat *const chat{m_chats.value(sessionId)}; chat != nullptr) {
        chat->sessionUpdate(sessionId, notification.value(u"update"_s).toObject());
    }
}

void AgentConnection::processFinished()
{
    if (m_install != nullptr || installInstead()) {
        return;
    }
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
    settle();
}

} // namespace kode::plugins::agents
