#pragma once

#include "AgentConnection.h"
#include "Chat.h"

#include <QAbstractListModel>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

#include <memory>
#include <vector>

namespace kode::plugins::agents
{

// A folder's sessions, the Agent page's tabs (docs/AGENTS.md, stage A2):
// each a Chat, any agent, several of one agent sharing its process (an
// AgentConnection, ended with its last tab); the tab shown, or none: the
// agents to pick from.
class ChatTabs : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Chats.at(folder) makes them.")
    // The tab shown; -1: the agents to pick from.
    Q_PROPERTY(qint32 current READ current WRITE setCurrent NOTIFY currentChanged)
    Q_PROPERTY(kode::plugins::agents::Chat *currentChat READ currentChat NOTIFY currentChanged)
    // The folder's past sessions, newest first: each {id, agent, title, updated}.
    Q_PROPERTY(QVariantList sessions READ sessions NOTIFY sessionsChanged)
public:
    enum Role : quint16 {
        ChatRole = Qt::UserRole + 1,
        TitleRole,
        AgentNameRole,
        IconUrlRole,
        StateRole,
    };

    explicit ChatTabs(QUrl folder, QObject *parent = nullptr);
    ~ChatTabs() override;
    ChatTabs(const ChatTabs &) = delete;
    ChatTabs &operator=(const ChatTabs &) = delete;
    ChatTabs(ChatTabs &&) = delete;
    ChatTabs &operator=(ChatTabs &&) = delete;

    [[nodiscard]] int rowCount(const QModelIndex &parent) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] qint32 current() const noexcept { return m_current; }
    void setCurrent(qint32 current);
    [[nodiscard]] Chat *currentChat() const;
    [[nodiscard]] QVariantList sessions() const;

    // A new session with the configured agent of `row` (Settings' order), in a new tab shown.
    Q_INVOKABLE void open(qint32 row);
    // The past session `id`, with the agent that had it; its tab if it is open.
    Q_INVOKABLE void load(const QString &id);
    Q_INVOKABLE void close(qint32 index);
    // The past session `id` taken off the list; a tab still open on it keeps it.
    Q_INVOKABLE void forget(const QString &id);

signals:
    void currentChanged();
    void sessionsChanged();

private:
    void add(const AgentConfig &agent, const QString &loadId);
    AgentConnection &connectionFor(const AgentConfig &agent);
    void dropUnused();
    void tabChanged(const Chat *chat);

    std::vector<std::unique_ptr<AgentConnection>> m_connections;
    std::vector<std::unique_ptr<Chat>> m_tabs;
    QUrl m_folder;
    qint32 m_current{-1};
};

} // namespace kode::plugins::agents
