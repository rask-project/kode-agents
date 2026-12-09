#include "Chat.h"

#include "AgentConfig.h"
#include "SessionOptions.h"

#include <Kode/Sdk/JsonRpc.h>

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
// The ACP's error for a session the agent needs a sign-in for.
constexpr qint64 kAuthRequired{-32000};

QJsonObject allSessions()
{
    return QJsonDocument::fromJson(QSettings{}.value(kSessionsKey).toString().toUtf8()).object();
}

} // namespace

QVariantList pastSessions(const QUrl &folder)
{
    return allSessions().value(folder.toString()).toArray().toVariantList();
}

Chat::Chat(AgentConnection &connection, QUrl folder, QString loadId, QObject *parent)
    : QObject{parent}
    , m_connection{&connection}
    , m_folder{std::move(folder)}
    , m_state{u"starting"_s}
    , m_loadId{std::move(loadId)}
{
    connect(&m_transcript, &Transcript::titleChanged, this, [this]() { setTitle(m_transcript.title()); });
    connect(&connection, &AgentConnection::stateChanged, this, &Chat::connectionChanged);
    // After the tab is made: its state changes are seen.
    QMetaObject::invokeMethod(this, &Chat::connectionChanged, Qt::QueuedConnection);
}

Chat::~Chat()
{
    if (m_connection != nullptr && !m_sessionId.isEmpty()) {
        m_connection->detach(m_sessionId);
    }
}

QString Chat::agentName() const
{
    return m_connection == nullptr ? QString{} : m_connection->agent().name;
}

QString Chat::iconUrl() const
{
    return m_connection == nullptr ? QString{} : m_connection->agent().iconUrl;
}

QVariantList Chat::authMethods() const
{
    return m_connection == nullptr ? QVariantList{} : m_connection->authMethods();
}

sdk::JsonRpc *Chat::rpc() const
{
    if (m_connection == nullptr || m_connection->state() != AgentConnection::State::Ready) {
        return nullptr;
    }
    return m_connection->rpc();
}

void Chat::connectionChanged()
{
    if (m_connection == nullptr) {
        return;
    }
    switch (m_connection->state()) {
    case AgentConnection::State::Failed:
        setState(u"failed"_s, m_connection->error());
        return;
    case AgentConnection::State::Ready:
        if (m_sessionId.isEmpty() && !m_opening) {
            openSession();
        }
        return;
    case AgentConnection::State::Starting:
        return;
    }
}

void Chat::openSession()
{
    sdk::JsonRpc *const connection{rpc()};
    if (connection == nullptr) {
        return;
    }
    m_opening = true;
    const bool loading{!m_loadId.isEmpty() && m_connection->canLoad()};
    QJsonObject params{{u"cwd"_s, cwd()}, {u"mcpServers"_s, QJsonArray{}}};
    if (loading) {
        params.insert(u"sessionId"_s, m_loadId);
        // The history comes as updates before the answer.
        m_connection->attach(m_loadId, this);
    }
    connection->request(
        loading ? u"session/load"_s : u"session/new"_s,
        params,
        this,
        [this, loading](std::expected<QJsonValue, sdk::JsonRpc::Error> answer) {
            m_opening = false;
            if (!answer && loading && m_connection != nullptr) {
                m_connection->detach(m_loadId);
            }
            if (!answer) {
                const bool signIn{answer.error().code == kAuthRequired && !authMethods().isEmpty()};
                setState(signIn ? u"authenticate"_s : u"failed"_s, answer.error().message);
                return;
            }
            m_sessionId = loading ? m_loadId : answer->toObject().value(u"sessionId"_s).toString();
            if (m_connection != nullptr) {
                m_connection->attach(m_sessionId, this);
            }
            sessionOpened(answer->toObject());
            if (!loading && !m_loadId.isEmpty()) {
                m_transcript.addNotice(tr("%1 cannot load a past session: this is a new one.").arg(agentName()));
            }
            setState(u"ready"_s);
        }
    );
}

void Chat::authenticate(const QString &methodId)
{
    sdk::JsonRpc *const connection{rpc()};
    if (m_state != u"authenticate"_s || connection == nullptr) {
        return;
    }
    setState(u"starting"_s);
    connection->request(
        u"authenticate"_s,
        QJsonObject{{u"methodId"_s, methodId}},
        this,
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
    if (m_state != u"ready"_s || rpc() == nullptr || text.trimmed().isEmpty()) {
        return;
    }
    m_transcript.addUser(text);
    if (m_title.isEmpty()) {
        constexpr qsizetype titleLength{80};
        setTitle(text.section(u'\n', 0, 0).left(titleLength));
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
    rpc()->request(u"session/prompt"_s, params, this, [this](std::expected<QJsonValue, sdk::JsonRpc::Error> answer) {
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
        remember();
        setState(u"ready"_s);
    });
}

void Chat::cancel()
{
    sdk::JsonRpc *const connection{rpc()};
    if (m_state != u"busy"_s || connection == nullptr) {
        return;
    }
    connection->notify(u"session/cancel"_s, QJsonObject{{u"sessionId"_s, m_sessionId}});
    const QJsonObject cancelled{{u"outcome"_s, QJsonObject{{u"outcome"_s, u"cancelled"_s}}}};
    for (const QVariant &id : m_transcript.cancelTurn()) {
        connection->respond(QJsonValue::fromVariant(id), cancelled);
    }
}

void Chat::answerPermission(qint32 row, const QString &optionId, const QString &name)
{
    const QVariant id{m_transcript.answerPermission(row, name)};
    sdk::JsonRpc *const connection{rpc()};
    if (!id.isValid() || connection == nullptr) {
        return;
    }
    connection->respond(
        QJsonValue::fromVariant(id),
        QJsonObject{{u"outcome"_s, QJsonObject{{u"outcome"_s, u"selected"_s}, {u"optionId"_s, optionId}}}}
    );
}

void Chat::setOption(const QString &id, const QString &value)
{
    sdk::JsonRpc *const connection{rpc()};
    if (connection == nullptr || m_sessionId.isEmpty()) {
        return;
    }
    if (id == QString::fromLatin1(modesOption)) {
        connection->request(
            u"session/set_mode"_s,
            QJsonObject{{u"sessionId"_s, m_sessionId}, {u"modeId"_s, value}},
            this,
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
    connection->request(
        u"session/set_config_option"_s,
        QJsonObject{{u"sessionId"_s, m_sessionId}, {u"configId"_s, id}, {u"value"_s, value}},
        this,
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

void Chat::sessionUpdate(const QJsonObject &update)
{
    if (applySessionUpdate(update)) {
        return;
    }
    countWriting(update);
    m_transcript.apply(update);
}

void Chat::permissionRequested(const QVariant &id, const QJsonObject &request)
{
    m_transcript.addPermission(id, request.value(u"toolCall"_s).toObject(), request.value(u"options"_s).toArray());
}

void Chat::setTitle(const QString &title)
{
    if (title.isEmpty() || title == m_title) {
        return;
    }
    m_title = title;
    emit titleChanged();
    remember();
}

void Chat::setState(const QString &state, const QString &error)
{
    m_state = state;
    m_error = error;
    emit stateChanged();
}

void Chat::remember()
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
    session.insert(u"agent"_s, agentName());
    if (!m_title.isEmpty()) {
        session.insert(u"title"_s, m_title);
    }
    session.insert(u"updated"_s, QDateTime::currentDateTime().toString(Qt::ISODate));
    list.prepend(session);
    while (list.size() > kSessionsKept) {
        list.removeLast();
    }
    all.insert(m_folder.toString(), list);
    QSettings{}.setValue(kSessionsKey, QString::fromUtf8(QJsonDocument{all}.toJson(QJsonDocument::Compact)));
    emit remembered();
}

QString Chat::cwd() const
{
    if (m_folder.isEmpty()) {
        return QDir::homePath();
    }
    return m_folder.isLocalFile() ? m_folder.toLocalFile() : m_folder.path();
}

} // namespace kode::plugins::agents
