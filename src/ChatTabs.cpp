#include "ChatTabs.h"

#include "ClientFiles.h"
#include "SessionList.h"

#include <Kode/Sdk/JsonRpc.h>

#include <QDateTime>
#include <QJSEngine>
#include <QLocale>
#include <QSettings>
#include <QTimer>

#include <algorithm>
#include <ranges>
#include <utility>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

// How long a closed session's agent is kept for session/close's answer.
constexpr qint32 kCloseWaitMs{2000};
constexpr auto followKey{"plugins/agents/settings/follow"};

QList<AgentConfig> configuredAgents()
{
    return agentsFromJson(QSettings{}.value(agentsKey).toString());
}

} // namespace

ChatTabs::ChatTabs(QUrl folder, QObject *parent) : QAbstractListModel{parent}, m_folder{std::move(folder)} {}

// The tabs first: each detaches from its connection.
ChatTabs::~ChatTabs()
{
    m_tabs.clear();
}

int ChatTabs::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_tabs.size());
}

QVariant ChatTabs::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || std::cmp_greater_equal(index.row(), m_tabs.size())) {
        return {};
    }
    Chat *const chat{m_tabs.at(static_cast<std::size_t>(index.row())).get()};
    switch (role) {
    case ChatRole:
        return QVariant::fromValue(chat);
    case TitleRole:
        return chat->title().isEmpty() ? chat->agentName() : chat->title();
    case AgentNameRole:
        return chat->agentName();
    case IconUrlRole:
        return chat->iconUrl();
    case StateRole:
        return chat->state();
    default:
        return {};
    }
}

QHash<int, QByteArray> ChatTabs::roleNames() const
{
    static const QHash<int, QByteArray> names{
        {ChatRole, "chat"},
        {TitleRole, "title"},
        {AgentNameRole, "agentName"},
        {IconUrlRole, "iconUrl"},
        {StateRole, "chatState"},
    };
    return names;
}

bool ChatTabs::follow() const
{
    return QSettings{}.value(followKey, false).toBool();
}

void ChatTabs::setFollow(bool follow)
{
    if (follow == this->follow()) {
        return;
    }
    QSettings{}.setValue(followKey, follow);
    std::ranges::for_each(m_tabs, [follow](const std::unique_ptr<Chat> &chat) { chat->setFollow(follow); });
    emit followChanged();
}

void ChatTabs::ask()
{
    std::optional<Attachment> selection{Chat::activeSelection()};
    if (Chat *const chat{currentChat()}; chat != nullptr && selection) {
        chat->addAttachment(*std::move(selection));
    } else if (chat == nullptr) {
        m_asked = std::move(selection);
    }
    askFocus();
}

void ChatTabs::askFocus()
{
    if (!m_focusAsked) {
        m_focusAsked = true;
        emit focusAskedChanged();
    }
}

void ChatTabs::focusTaken()
{
    if (m_focusAsked) {
        m_focusAsked = false;
        emit focusAskedChanged();
    }
}

void ChatTabs::setCurrent(qint32 current)
{
    const qint32 shown{current < 0 || std::cmp_greater_equal(current, m_tabs.size()) ? -1 : current};
    if (shown == m_current) {
        return;
    }
    m_current = shown;
    emit currentChanged();
}

Chat *ChatTabs::currentChat() const
{
    return m_current < 0 ? nullptr : m_tabs.at(static_cast<std::size_t>(m_current)).get();
}

QVariantList ChatTabs::sessions() const
{
    QVariantList listed;
    for (const QVariantList &sessions : m_listed) {
        listed += sessions;
    }
    QVariantList merged(mergedSessions(pastSessions(m_folder), listed));
    const QStringList hidden{hiddenSessions(m_folder)};
    merged.removeIf([&hidden](const QVariant &session) {
        return hidden.contains(session.toMap().value(u"id"_s).toString());
    });
    // When, as the list shows it: today's by the time, the others by the date.
    const QLocale locale;
    const QDate today{QDate::currentDate()};
    for (QVariant &session : merged) {
        QVariantMap entry{session.toMap()};
        const QDateTime updated{QDateTime::fromString(entry.value(u"updated"_s).toString(), Qt::ISODateWithMs)};
        if (!updated.isValid()) {
            continue;
        }
        const QDateTime local{updated.toLocalTime()};
        entry.insert(
            u"when"_s,
            local.date() == today ? locale.toString(local.time(), QLocale::ShortFormat)
                                  : locale.toString(local.date(), QLocale::ShortFormat)
        );
        session = entry;
    }
    return merged;
}

QVariantList ChatTabs::agentSessions() const
{
    QVariantList shown(sessions());
    shown.removeIf([this](const QVariant &session) {
        return session.toMap().value(u"agent"_s).toString() != m_browsingAgent.name;
    });
    return shown;
}

void ChatTabs::browse(qint32 row)
{
    const QList<AgentConfig> agents{configuredAgents()};
    if (row < 0 || row >= agents.size()) {
        return;
    }
    stopBrowsing();
    m_browsing = row;
    m_browsingAgent = agents.at(row);
    AgentConnection &connection{connectionFor(m_browsingAgent)};
    m_browsingHold = hold(connection);
    connect(&connection, &AgentConnection::authChanged, this, &ChatTabs::browsedAuthChanged, Qt::UniqueConnection);
    setBrowsingState(u"starting"_s);
    emit sessionsChanged();
    connection.whenSettled(this, [this, &connection, held = m_browsingHold]() { browsed(connection, held); });
}

void ChatTabs::browsed(AgentConnection &connection, quint64 held)
{
    if (held != m_browsingHold) {
        return;
    }
    if (connection.state() == AgentConnection::State::Failed) {
        setBrowsingState(u"failed"_s, connection.error());
        return;
    }
    if (!connection.canList()) {
        setBrowsingState(u"ready"_s);
        return;
    }
    setBrowsingState(u"listing"_s);
    const QString name{connection.agent().name};
    const bool deletable{connection.canDelete()};
    connection.listSessions(
        folderPath(m_folder),
        this,
        [this, held, name, deletable](const std::expected<QJsonArray, QString> &sessions) {
            if (sessions) {
                m_listed.insert(name, listedSessions(*sessions, name, deletable));
                emit sessionsChanged();
            }
            if (held == m_browsingHold) {
                setBrowsingState(sessions ? u"ready"_s : u"failed"_s, sessions ? QString{} : sessions.error());
            }
        }
    );
}

void ChatTabs::stopBrowsing()
{
    if (m_browsing < 0) {
        return;
    }
    const quint64 held{std::exchange(m_browsingHold, 0)};
    m_browsing = -1;
    m_browsingAgent = {};
    m_browsingSigningIn = false;
    setBrowsingState({});
    release(held);
}

AgentConnection *ChatTabs::browsed() const
{
    const AgentConnection *const held{m_holds.value(m_browsingHold)};
    const auto found{std::ranges::find_if(m_connections, [held](const auto &connection) {
        return connection.get() == held;
    })};
    return held == nullptr || found == m_connections.end() ? nullptr : found->get();
}

void ChatTabs::browsedAuthChanged()
{
    if (sender() == browsed()) {
        emit browsingChanged();
    }
}

QString ChatTabs::browsingAuthState() const
{
    const AgentConnection *const connection{browsed()};
    return connection == nullptr ? QString{} : connection->authState();
}

QString ChatTabs::browsingAccount() const
{
    const AgentConnection *const connection{browsed()};
    return connection == nullptr ? QString{} : connection->account();
}

bool ChatTabs::browsingCanSignOut() const
{
    const AgentConnection *const connection{browsed()};
    return connection != nullptr && connection->canLogout() && connection->authState() == u"authenticated"_s;
}

QVariantList ChatTabs::browsingSignInMethods() const
{
    const AgentConnection *const connection{browsed()};
    return connection == nullptr || connection->state() != AgentConnection::State::Ready ? QVariantList{}
                                                                                         : connection->authMethods();
}

void ChatTabs::signIn(const QString &methodId)
{
    AgentConnection *const connection{browsed()};
    if (connection == nullptr || connection->state() != AgentConnection::State::Ready) {
        return;
    }
    if (connection->isTerminalMethod(methodId)) {
        const std::expected<void, QString> opened{connection->signInInTerminal(methodId)};
        m_browsingSigningIn = opened.has_value();
        setBrowsingState(m_browsingState, opened ? QString{} : opened.error());
        return;
    }
    connection->authenticate(methodId, this, [this](const std::expected<void, QString> &done) {
        setBrowsingState(m_browsingState, done ? QString{} : done.error());
    });
}

void ChatTabs::continueSignIn()
{
    AgentConnection *const connection{browsed()};
    m_browsingSigningIn = false;
    if (connection != nullptr && !connection->tellsAuthStatus()) {
        // Started again to read its new sign-in (OpenCode's provider), its sessions listed again.
        connection->retire();
        browse(m_browsing);
        return;
    }
    if (connection != nullptr) {
        connection->refreshAuthStatus();
    }
    emit browsingChanged();
}

void ChatTabs::signOut()
{
    AgentConnection *const connection{browsed()};
    if (connection == nullptr) {
        return;
    }
    connection->logout(this, [this](const QString &error) { setBrowsingState(m_browsingState, error); });
}

void ChatTabs::setBrowsingState(const QString &state, const QString &error)
{
    m_browsingState = state;
    m_browsingError = error;
    emit browsingChanged();
}

void ChatTabs::open(qint32 row)
{
    const QList<AgentConfig> agents{configuredAgents()};
    if (row < 0 || row >= agents.size()) {
        return;
    }
    add(agents.at(row), {});
    stopBrowsing();
}

void ChatTabs::load(const QString &id)
{
    const QVariantList past(sessions());
    const auto session{std::ranges::find_if(past, [&id](const QVariant &value) {
        return value.toMap().value(u"id"_s).toString() == id;
    })};
    if (session == past.end()) {
        return;
    }
    const auto open{std::ranges::find_if(m_tabs, [&id](const auto &chat) { return chat->sessionId() == id; })};
    if (open != m_tabs.end()) {
        setCurrent(static_cast<qint32>(std::distance(m_tabs.begin(), open)));
        askFocus();
        stopBrowsing();
        return;
    }
    const QVariantMap entry{session->toMap()};
    const QList<AgentConfig> agents{configuredAgents()};
    const auto found{std::ranges::find(agents, entry.value(u"agent"_s).toString(), &AgentConfig::name)};
    if (found != agents.end()) {
        add(*found,
            Chat::Past{
                .id = id,
                .title = entry.value(u"title"_s).toString(),
                .named = entry.value(u"named"_s).toBool(),
            });
    }
    stopBrowsing();
}

void ChatTabs::close(qint32 index)
{
    if (index < 0 || std::cmp_greater_equal(index, m_tabs.size())) {
        return;
    }
    beginRemoveRows({}, index, index);
    const auto at{m_tabs.begin() + index};
    std::unique_ptr<Chat> closed{std::move(*at)};
    m_tabs.erase(at);
    endRemoveRows();
    if (closed->state() == u"busy"_s) {
        emit workingChanged();
    }
    if (std::cmp_greater_equal(m_current, m_tabs.size()) || m_current > index) {
        m_current = std::max<qint32>(m_current - 1, m_tabs.empty() ? -1 : 0);
    }
    emit currentChanged();
    // The agent frees the session; its process waits for the answer, a while at most.
    if (const AgentConnection *const connection{closed->connection()};
        connection != nullptr && connection->state() == AgentConnection::State::Ready && connection->canClose() &&
        !closed->sessionId().isEmpty()) {
        const quint64 held{hold(*connection)};
        connection->rpc()->request(
            u"session/close"_s,
            QJsonObject{{u"sessionId"_s, closed->sessionId()}},
            this,
            [this, held](const std::expected<QJsonValue, sdk::JsonRpc::Error> &) { release(held); }
        );
        QTimer::singleShot(kCloseWaitMs, this, [this, held]() { release(held); });
    }
    // After its conversation, which the view removes later and whose bindings read it until then.
    closed.release()->deleteLater();
    dropUnused();
}

void ChatTabs::forget(const QString &id)
{
    forgetSession(m_folder, id);
    setSessionHidden(m_folder, id, true);
    emit sessionsChanged();
}

void ChatTabs::remove(const QString &id)
{
    const QVariantList past(sessions());
    const auto session{std::ranges::find_if(past, [&id](const QVariant &value) {
        return value.toMap().value(u"id"_s).toString() == id;
    })};
    if (session == past.end()) {
        return;
    }
    const QVariantMap entry{session->toMap()};
    const QList<AgentConfig> agents{configuredAgents()};
    const auto agent{std::ranges::find(agents, entry.value(u"agent"_s).toString(), &AgentConfig::name)};
    if (!entry.value(u"deletable"_s).toBool() || agent == agents.end()) {
        forget(id);
        return;
    }
    AgentConnection &connection{connectionFor(*agent)};
    const quint64 held{hold(connection)};
    const auto open{std::ranges::find_if(m_tabs, [&id](const auto &chat) { return chat->sessionId() == id; })};
    if (open != m_tabs.end()) {
        close(static_cast<qint32>(std::distance(m_tabs.begin(), open)));
    }
    connection.whenSettled(this, [this, &connection, held, id, name = agent->name]() {
        if (connection.state() != AgentConnection::State::Ready || !connection.canDelete()) {
            release(held);
            emit failed(
                connection.state() == AgentConnection::State::Ready ? tr("%1 cannot delete its sessions.").arg(name)
                                                                    : connection.error()
            );
            return;
        }
        connection.rpc()->request(
            u"session/delete"_s,
            QJsonObject{{u"sessionId"_s, id}},
            this,
            [this, held, id, name](const std::expected<QJsonValue, sdk::JsonRpc::Error> &answer) {
                release(held);
                if (!answer) {
                    emit failed(answer.error().message);
                    return;
                }
                sessionDeleted(name, id);
            }
        );
    });
}

void ChatTabs::sessionDeleted(const QString &agent, const QString &id)
{
    forgetSession(m_folder, id);
    if (const auto listed{m_listed.find(agent)}; listed != m_listed.end()) {
        listed->removeIf([&id](const QVariant &session) { return session.toMap().value(u"id"_s).toString() == id; });
    }
    emit sessionsChanged();
}

quint64 ChatTabs::hold(const AgentConnection &connection)
{
    m_holds.insert(++m_holdSerial, &connection);
    return m_holdSerial;
}

void ChatTabs::release(quint64 hold)
{
    if (m_holds.remove(hold)) {
        dropUnused();
    }
}

void ChatTabs::add(const AgentConfig &agent, const Chat::Past &past)
{
    AgentConnection &connection{connectionFor(agent)};
    auto chat{std::make_unique<Chat>(connection, m_folder, past)};
    chat->setFollow(follow());
    if (std::optional<Attachment> asked{std::exchange(m_asked, std::nullopt)}; asked) {
        chat->addAttachment(*std::move(asked));
    }
    // Ours: QML would collect what a model's role returns.
    QJSEngine::setObjectOwnership(chat.get(), QJSEngine::CppOwnership);
    const Chat *const added{chat.get()};
    connect(chat.get(), &Chat::stateChanged, this, [this, added]() {
        tabChanged(added);
        emit workingChanged();
    });
    connect(chat.get(), &Chat::titleChanged, this, [this, added]() { tabChanged(added); });
    connect(chat.get(), &Chat::remembered, this, &ChatTabs::sessionsChanged);
    const auto row{static_cast<qint32>(m_tabs.size())};
    beginInsertRows({}, row, row);
    m_tabs.emplace_back(std::move(chat));
    endInsertRows();
    setCurrent(row);
    askFocus();
}

AgentConnection &ChatTabs::connectionFor(const AgentConfig &agent)
{
    // The agent's running process, unless its configuration changed or it failed.
    const auto running{std::ranges::find_if(m_connections, [&agent](const auto &connection) {
        return connection->state() != AgentConnection::State::Failed && !connection->retired() &&
               connection->agent() == agent;
    })};
    if (running != m_connections.end()) {
        return **running;
    }
    return *m_connections.emplace_back(std::make_unique<AgentConnection>(agent, m_folder));
}

void ChatTabs::dropUnused()
{
    std::erase_if(m_connections, [this](const auto &connection) {
        return std::ranges::none_of(
                   m_tabs,
                   [&connection](const auto &chat) { return chat->connection() == connection.get(); }
               ) &&
               std::ranges::find(m_holds, connection.get()) == m_holds.end();
    });
}

QStringList ChatTabs::working() const
{
    QStringList agents;
    for (const auto &tab : m_tabs | std::views::filter([](const auto &tab) { return tab->state() == u"busy"_s; })) {
        agents.emplace_back(tab->agentName());
    }
    return agents;
}

void ChatTabs::tabChanged(const Chat *chat)
{
    const auto found{std::ranges::find_if(m_tabs, [chat](const auto &tab) { return tab.get() == chat; })};
    if (found == m_tabs.end()) {
        return;
    }
    const QModelIndex at{index(static_cast<qint32>(std::distance(m_tabs.begin(), found)))};
    emit dataChanged(at, at);
}

} // namespace kode::plugins::agents
