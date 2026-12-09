#include "ChatTabs.h"

#include <QJSEngine>
#include <QSettings>

#include <algorithm>
#include <utility>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{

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
    return pastSessions(m_folder);
}

void ChatTabs::open(qint32 row)
{
    const QList<AgentConfig> agents{agentsFromJson(QSettings{}.value(agentsKey).toString())};
    if (row < 0 || row >= agents.size()) {
        return;
    }
    add(agents.at(row), {});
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
        return;
    }
    const QString agent{session->toMap().value(u"agent"_s).toString()};
    const QList<AgentConfig> agents{agentsFromJson(QSettings{}.value(agentsKey).toString())};
    const auto found{std::ranges::find(agents, agent, &AgentConfig::name)};
    if (found != agents.end()) {
        add(*found, id);
    }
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
    if (std::cmp_greater_equal(m_current, m_tabs.size()) || m_current > index) {
        m_current = std::max<qint32>(m_current - 1, m_tabs.empty() ? -1 : 0);
    }
    emit currentChanged();
    closed.reset();
    dropUnused();
}

void ChatTabs::forget(const QString &id)
{
    forgetSession(m_folder, id);
    emit sessionsChanged();
}

void ChatTabs::add(const AgentConfig &agent, const QString &loadId)
{
    AgentConnection &connection{connectionFor(agent)};
    auto chat{std::make_unique<Chat>(connection, m_folder, loadId)};
    // Ours: QML would collect what a model's role returns.
    QJSEngine::setObjectOwnership(chat.get(), QJSEngine::CppOwnership);
    const Chat *const added{chat.get()};
    connect(chat.get(), &Chat::stateChanged, this, [this, added]() { tabChanged(added); });
    connect(chat.get(), &Chat::titleChanged, this, [this, added]() { tabChanged(added); });
    connect(chat.get(), &Chat::remembered, this, &ChatTabs::sessionsChanged);
    const auto row{static_cast<qint32>(m_tabs.size())};
    beginInsertRows({}, row, row);
    m_tabs.emplace_back(std::move(chat));
    endInsertRows();
    setCurrent(row);
}

AgentConnection &ChatTabs::connectionFor(const AgentConfig &agent)
{
    // The agent's running process, unless its configuration changed or it failed.
    const auto running{std::ranges::find_if(m_connections, [&agent](const auto &connection) {
        return connection->state() != AgentConnection::State::Failed && connection->agent() == agent;
    })};
    if (running != m_connections.end()) {
        return **running;
    }
    return *m_connections.emplace_back(std::make_unique<AgentConnection>(agent, m_folder));
}

void ChatTabs::dropUnused()
{
    std::erase_if(m_connections, [this](const auto &connection) {
        return std::ranges::none_of(m_tabs, [&connection](const auto &chat) {
            return chat->connection() == connection.get();
        });
    });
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
