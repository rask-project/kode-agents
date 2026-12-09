#include "Chat.h"

#include "AgentConfig.h"
#include "SessionOptions.h"

#include <Kode/Sdk/JsonRpc.h>
#include <Kode/Sdk/Process.h>

#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

// The folders' past sessions: a JSON object, each folder's URL to its sessions, newest first.
constexpr auto kSessionsKey = "plugins/agents/settings/sessions";
constexpr qsizetype kSessionsKept{20};
// The ACP's version Kode speaks.
constexpr qint32 kProtocolVersion{1};
// The ACP's error for a session the agent needs a sign-in for.
constexpr qint64 kAuthRequired{-32000};
constexpr qint64 kMethodNotFound{-32601};

QJsonObject allSessions()
{
    return QJsonDocument::fromJson(QSettings{}.value(kSessionsKey).toString().toUtf8()).object();
}

QJsonObject objectOf(const QVariant &value)
{
    return QJsonValue::fromVariant(value).toObject();
}

} // namespace

Chat::Chat(QUrl folder, QObject *parent) : QObject{parent}, m_folder{std::move(folder)}, m_state{u"stopped"_s}
{
    connect(&m_transcript, &Transcript::titleChanged, this, [this]() { remember(m_transcript.title()); });
}

Chat::~Chat() = default;

QVariantList Chat::sessions() const
{
    return allSessions().value(m_folder.toString()).toArray().toVariantList();
}

void Chat::start(qint32 row)
{
    launch(row, {});
}

void Chat::load(const QString &id)
{
    const QJsonArray list(allSessions().value(m_folder.toString()).toArray());
    const auto session{std::ranges::find_if(list, [&id](const auto &value) {
        return value.toObject().value(u"id"_s).toString() == id;
    })};
    if (session == list.end()) {
        return;
    }
    const QString agent{(*session).toObject().value(u"agent"_s).toString()};
    const QList<AgentConfig> agents{agentsFromJson(QSettings{}.value(agentsKey).toString())};
    const auto found{std::ranges::find(agents, agent, &AgentConfig::name)};
    if (found == agents.end()) {
        setState(u"failed"_s, tr("%1, the agent of that session, is no longer configured.").arg(agent));
        return;
    }
    launch(static_cast<qint32>(std::distance(agents.begin(), found)), id);
}

void Chat::launch(qint32 row, const QString &loadId)
{
    stop();
    const QList<AgentConfig> agents{agentsFromJson(QSettings{}.value(agentsKey).toString())};
    if (row < 0 || row >= agents.size()) {
        setState(u"failed"_s, tr("No such agent."));
        return;
    }
    const AgentConfig &agent{agents.at(row)};
    m_agentName = agent.name;
    m_loadId = loadId;
    m_sessionId.clear();
    m_authMethods.clear();
    m_canLoad = false;
    m_titled = !loadId.isEmpty();
    m_transcript.clear();
    setOptions({});
    m_commands.clear();
    emit commandsChanged();
    m_usage.clear();
    emit usageChanged();

    m_process = std::make_unique<sdk::Process>();
    m_process->setFolder(m_folder);
    m_process->setProgram(agent.executable);
    m_process->setArguments(splitArguments(agent.arguments));
    m_process->setEnvironment(environmentChanges(agent.environment));
    m_rpc = std::make_unique<sdk::JsonRpc>();
    m_rpc->setFraming(sdk::JsonRpc::Lines);
    m_rpc->setProcess(m_process.get());
    connect(m_rpc.get(), &sdk::JsonRpc::notified, this, &Chat::notified);
    connect(m_rpc.get(), &sdk::JsonRpc::requested, this, &Chat::requested);
    connect(m_process.get(), &sdk::Process::finished, this, &Chat::processFinished);
    setState(u"starting"_s);
    m_process->start();

    const QJsonObject params{
        {u"protocolVersion"_s, kProtocolVersion},
        {u"clientCapabilities"_s,
         QJsonObject{
             {u"fs"_s, QJsonObject{{u"readTextFile"_s, false}, {u"writeTextFile"_s, false}}},
             {u"terminal"_s, false},
         }},
        {u"clientInfo"_s, QJsonObject{{u"name"_s, u"kode"_s}, {u"title"_s, u"Kode"_s}, {u"version"_s, u"1"_s}}},
    };
    const sdk::JsonRpc *const rpc{m_rpc.get()};
    m_rpc->request(u"initialize"_s, params, rpc, [this](std::expected<QJsonValue, sdk::JsonRpc::Error> answer) {
        if (!answer) {
            setState(u"failed"_s, answer.error().message);
            return;
        }
        initialized(answer->toObject());
    });
}

void Chat::initialized(const QJsonObject &result)
{
    const qint32 version{result.value(u"protocolVersion"_s).toInt()};
    if (version != kProtocolVersion) {
        setState(
            u"failed"_s,
            tr("The agent speaks the ACP's version %1; Kode speaks %2.").arg(version).arg(kProtocolVersion)
        );
        return;
    }
    m_canLoad = result.value(u"agentCapabilities"_s).toObject().value(u"loadSession"_s).toBool();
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
    openSession();
}

void Chat::openSession()
{
    const bool loading{!m_loadId.isEmpty() && m_canLoad};
    QJsonObject params{{u"cwd"_s, cwd()}, {u"mcpServers"_s, QJsonArray{}}};
    if (loading) {
        params.insert(u"sessionId"_s, m_loadId);
    }
    const sdk::JsonRpc *const rpc{m_rpc.get()};
    m_rpc->request(
        loading ? u"session/load"_s : u"session/new"_s,
        params,
        rpc,
        [this, loading](std::expected<QJsonValue, sdk::JsonRpc::Error> answer) {
            if (!answer) {
                const bool signIn{answer.error().code == kAuthRequired && !m_authMethods.isEmpty()};
                setState(signIn ? u"authenticate"_s : u"failed"_s, answer.error().message);
                return;
            }
            m_sessionId = loading ? m_loadId : answer->toObject().value(u"sessionId"_s).toString();
            sessionOpened(answer->toObject());
            if (!loading && !m_loadId.isEmpty()) {
                m_transcript.addNotice(tr("%1 cannot load a past session: this is a new one.").arg(m_agentName));
            }
            setState(u"ready"_s);
        }
    );
}

void Chat::authenticate(const QString &methodId)
{
    if (m_state != u"authenticate"_s || m_rpc == nullptr) {
        return;
    }
    setState(u"starting"_s);
    const sdk::JsonRpc *const rpc{m_rpc.get()};
    m_rpc->request(
        u"authenticate"_s,
        QJsonObject{{u"methodId"_s, methodId}},
        rpc,
        [this](std::expected<QJsonValue, sdk::JsonRpc::Error> answer) {
            if (!answer) {
                setState(u"authenticate"_s, answer.error().message);
                return;
            }
            openSession();
        }
    );
}

void Chat::send(const QString &text)
{
    if (m_state != u"ready"_s || text.trimmed().isEmpty()) {
        return;
    }
    m_transcript.addUser(text);
    if (!m_titled) {
        m_titled = true;
        remember(text.section(u'\n', 0, 0).left(80));
    }
    setState(u"busy"_s);
    m_turn.start();
    m_written = 0;
    m_firstWriting = -1;
    m_lastWriting = 0;
    const QJsonObject params{
        {u"sessionId"_s, m_sessionId},
        {u"prompt"_s, QJsonArray{QJsonObject{{u"type"_s, u"text"_s}, {u"text"_s, text}}}},
    };
    const sdk::JsonRpc *const rpc{m_rpc.get()};
    m_rpc->request(u"session/prompt"_s, params, rpc, [this](std::expected<QJsonValue, sdk::JsonRpc::Error> answer) {
        if (!answer) {
            m_transcript.addNotice(answer.error().message);
        } else if (const QString reason{answer->toObject().value(u"stopReason"_s).toString()};
                   reason == u"cancelled"_s) {
            m_transcript.addNotice(tr("Stopped."));
        } else if (reason == u"refusal"_s) {
            m_transcript.addNotice(tr("The agent refused."));
        } else if (reason == u"max_tokens"_s || reason == u"max_turn_requests"_s) {
            m_transcript.addNotice(tr("The agent stopped: it reached its limit."));
        }
        turnEnded(answer ? answer->toObject() : QJsonObject{});
        remember({});
        setState(u"ready"_s);
    });
}

void Chat::cancel()
{
    if (m_state != u"busy"_s || m_rpc == nullptr) {
        return;
    }
    m_rpc->notify(u"session/cancel"_s, QJsonObject{{u"sessionId"_s, m_sessionId}});
    const QJsonObject cancelled{{u"outcome"_s, QJsonObject{{u"outcome"_s, u"cancelled"_s}}}};
    for (const QVariant &id : m_transcript.cancelTurn()) {
        m_rpc->respond(QJsonValue::fromVariant(id), cancelled);
    }
}

void Chat::stop()
{
    m_rpc.reset();
    m_process.reset();
    if (m_state != u"stopped"_s) {
        setState(u"stopped"_s);
    }
}

void Chat::answerPermission(qint32 row, const QString &optionId, const QString &name)
{
    const QVariant id{m_transcript.answerPermission(row, name)};
    if (!id.isValid() || m_rpc == nullptr) {
        return;
    }
    m_rpc->respond(
        QJsonValue::fromVariant(id),
        QJsonObject{{u"outcome"_s, QJsonObject{{u"outcome"_s, u"selected"_s}, {u"optionId"_s, optionId}}}}
    );
}

void Chat::setOption(const QString &id, const QString &value)
{
    if (m_rpc == nullptr || m_sessionId.isEmpty()) {
        return;
    }
    const sdk::JsonRpc *const rpc{m_rpc.get()};
    if (id == QString::fromLatin1(modesOption)) {
        m_rpc->request(
            u"session/set_mode"_s,
            QJsonObject{{u"sessionId"_s, m_sessionId}, {u"modeId"_s, value}},
            rpc,
            [this, id, value](std::expected<QJsonValue, sdk::JsonRpc::Error> answer) {
                if (!answer) {
                    m_transcript.addNotice(answer.error().message);
                    return;
                }
                setOptions(withValue(m_options, id, value));
            }
        );
        return;
    }
    m_rpc->request(
        u"session/set_config_option"_s,
        QJsonObject{{u"sessionId"_s, m_sessionId}, {u"configId"_s, id}, {u"value"_s, value}},
        rpc,
        [this](std::expected<QJsonValue, sdk::JsonRpc::Error> answer) {
            if (!answer) {
                m_transcript.addNotice(answer.error().message);
                // The options as they were.
                emit optionsChanged();
                return;
            }
            replaceConfigOptions(answer->toObject().value(u"configOptions"_s).toArray());
        }
    );
}

QVariantList Chat::commandsMatching(const QString &text) const
{
    return agents::commandsMatching(m_commands, text);
}

void Chat::sessionOpened(const QJsonObject &result)
{
    QVariantList options(configOptionsFrom(result.value(u"configOptions"_s).toArray()));
    if (const QVariantMap modes{optionFromModes(result.value(u"modes"_s).toObject())};
        !modes.isEmpty() && !hasCategory(options, u"mode"_s)) {
        options.prepend(modes);
    }
    setOptions(std::move(options));
}

void Chat::replaceConfigOptions(const QJsonArray &configOptions)
{
    QVariantList options(configOptionsFrom(configOptions));
    // The modes' option stays while the agent has no mode among its options.
    const auto modes{std::ranges::find_if(m_options, [](const QVariant &option) {
        return option.toMap().value(u"id"_s).toString() == QString::fromLatin1(modesOption);
    })};
    if (modes != m_options.end() && !hasCategory(options, u"mode"_s)) {
        options.prepend(*modes);
    }
    setOptions(std::move(options));
}

void Chat::setOptions(QVariantList options)
{
    m_options = std::move(options);
    emit optionsChanged();
}

bool Chat::applySessionUpdate(const QJsonObject &update)
{
    const QString kind{update.value(u"sessionUpdate"_s).toString()};
    if (kind == u"config_option_update"_s) {
        replaceConfigOptions(update.value(u"configOptions"_s).toArray());
        return true;
    }
    if (kind == u"current_mode_update"_s) {
        setOptions(withValue(m_options, QString::fromLatin1(modesOption), update.value(u"currentModeId"_s).toString()));
        return true;
    }
    if (kind == u"available_commands_update"_s) {
        m_commands = commandsFrom(update.value(u"availableCommands"_s).toArray());
        emit commandsChanged();
        return true;
    }
    if (kind == u"usage_update"_s) {
        const QJsonObject cost{update.value(u"cost"_s).toObject()};
        m_usage = contextUsage(
            update.value(u"used"_s).toInteger(),
            update.value(u"size"_s).toInteger(),
            cost.value(u"amount"_s).toDouble(),
            cost.value(u"currency"_s).toString()
        );
        emit usageChanged();
        return true;
    }
    return false;
}

void Chat::countWriting(const QJsonObject &update)
{
    const QString kind{update.value(u"sessionUpdate"_s).toString()};
    if (m_state != u"busy"_s || (kind != u"agent_message_chunk"_s && kind != u"agent_thought_chunk"_s)) {
        return;
    }
    const qint64 now{m_turn.elapsed()};
    if (m_firstWriting < 0) {
        m_firstWriting = now;
    }
    m_lastWriting = now;
    m_written += contentText(update.value(u"content"_s).toObject()).size();
}

void Chat::turnEnded(const QJsonObject &result)
{
    // The ACP's draft: the turn's tokens, when the agent tells them; else ~4 characters a token.
    constexpr qint64 charactersPerToken{4};
    const QJsonObject usage{result.value(u"usage"_s).toObject()};
    const bool told{usage.contains(u"outputTokens"_s)};
    const qint64 tokens{
        told ? usage.value(u"outputTokens"_s).toInteger() + usage.value(u"thoughtTokens"_s).toInteger()
             : (m_written + charactersPerToken - 1) / charactersPerToken
    };
    const qint64 writing{m_firstWriting < 0 ? 0 : m_lastWriting - m_firstWriting};
    m_transcript.addStats(turnStats(m_turn.elapsed(), writing, tokens, !told));
}

void Chat::requested(const QVariant &id, const QString &method, const QVariant &params)
{
    if (method == u"session/request_permission"_s) {
        const QJsonObject request{objectOf(params)};
        m_transcript.addPermission(id, request.value(u"toolCall"_s).toObject(), request.value(u"options"_s).toArray());
        return;
    }
    m_rpc->respondError(QJsonValue::fromVariant(id), kMethodNotFound, tr("Kode does not answer %1 yet.").arg(method));
}

void Chat::notified(const QString &method, const QVariant &params)
{
    if (method != u"session/update"_s) {
        return;
    }
    const QJsonObject update{objectOf(params).value(u"update"_s).toObject()};
    if (applySessionUpdate(update)) {
        return;
    }
    countWriting(update);
    m_transcript.apply(update);
}

void Chat::processFinished()
{
    if (m_state == u"stopped"_s || m_process == nullptr) {
        return;
    }
    QString why{m_process->error()};
    const QString errors{m_process->errorText().trimmed()};
    if (!errors.isEmpty()) {
        why += (why.isEmpty() ? QString{} : u"\n"_s) + errors.section(u'\n', -6);
    }
    setState(u"failed"_s, why.isEmpty() ? tr("%1 ended.").arg(m_agentName) : why);
}

void Chat::setState(const QString &state, const QString &error)
{
    m_state = state;
    m_error = error;
    emit stateChanged();
}

void Chat::remember(const QString &title)
{
    if (m_sessionId.isEmpty()) {
        return;
    }
    QJsonObject all{allSessions()};
    QJsonArray list(all.value(m_folder.toString()).toArray());
    QJsonObject session;
    for (qsizetype at{0}; at < list.size(); ++at) {
        if (list.at(at).toObject().value(u"id"_s).toString() == m_sessionId) {
            session = list.at(at).toObject();
            list.removeAt(at);
            break;
        }
    }
    session.insert(u"id"_s, m_sessionId);
    session.insert(u"agent"_s, m_agentName);
    if (!title.isEmpty()) {
        session.insert(u"title"_s, title);
    }
    session.insert(u"updated"_s, QDateTime::currentDateTime().toString(Qt::ISODate));
    list.prepend(session);
    while (list.size() > kSessionsKept) {
        list.removeLast();
    }
    all.insert(m_folder.toString(), list);
    QSettings{}.setValue(kSessionsKey, QString::fromUtf8(QJsonDocument{all}.toJson(QJsonDocument::Compact)));
    emit sessionsChanged();
}

QString Chat::cwd() const
{
    if (m_folder.isEmpty()) {
        return QDir::homePath();
    }
    return m_folder.isLocalFile() ? m_folder.toLocalFile() : m_folder.path();
}

} // namespace kode::plugins::agents
