#pragma once

#include "AgentConnection.h"
#include "Chat.h"

#include <QAbstractListModel>
#include <QStringList>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

#include <memory>
#include <vector>

namespace kode::plugins::agents
{

// A folder's sessions, the Agent page's tabs (docs/AGENTS.md, stages A2,
// A5): each a Chat, any agent, several of one agent sharing its process (an
// AgentConnection, ended with its last tab, or once a request it is held for
// is answered); the tab shown, or none: the agents to pick from — one picked
// is started and its past sessions shown (the plugin's own and those it
// lists), a session opening only once one or a new one is chosen.
class ChatTabs : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Chats.at(folder) makes them.")
    // The tab shown; -1: the agents to pick from.
    Q_PROPERTY(qint32 current READ current WRITE setCurrent NOTIFY currentChanged)
    // A11: the agents' reads and edits previewed in the editor as they happen; kept in settings.
    Q_PROPERTY(bool follow READ follow WRITE setFollow NOTIFY followChanged)
    // Ask Agent (A12) wants the composer focused: the page takes it, then focusTaken().
    Q_PROPERTY(bool focusAsked READ focusAsked NOTIFY focusAskedChanged)
    Q_PROPERTY(kode::plugins::agents::Chat *currentChat READ currentChat NOTIFY currentChanged)
    // The configured agent (Settings' row) whose sessions are shown, started for them; -1: none.
    Q_PROPERTY(qint32 browsing READ browsing NOTIFY browsingChanged)
    Q_PROPERTY(QString browsingName READ browsingName NOTIFY browsingChanged)
    Q_PROPERTY(QString browsingIconUrl READ browsingIconUrl NOTIFY browsingChanged)
    // starting, listing, ready or failed (browsingError says why).
    Q_PROPERTY(QString browsingState READ browsingState NOTIFY browsingChanged)
    Q_PROPERTY(QString browsingError READ browsingError NOTIFY browsingChanged)
    // Its sign-in (A6): auth/status's state (empty: not told) and account, Sign Out offered,
    // its ways to sign in, one being done in Terminal.
    Q_PROPERTY(QString browsingAuthState READ browsingAuthState NOTIFY browsingChanged)
    Q_PROPERTY(QString browsingAccount READ browsingAccount NOTIFY browsingChanged)
    Q_PROPERTY(bool browsingCanSignOut READ browsingCanSignOut NOTIFY browsingChanged)
    Q_PROPERTY(QVariantList browsingSignInMethods READ browsingSignInMethods NOTIFY browsingChanged)
    Q_PROPERTY(bool browsingSigningIn READ browsingSigningIn NOTIFY browsingChanged)
    // Its past sessions in the folder, newest first, as sessions() gives them.
    Q_PROPERTY(QVariantList agentSessions READ agentSessions NOTIFY sessionsChanged)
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
    [[nodiscard]] bool follow() const;
    void setFollow(bool follow);
    // Ask Agent: the editor's selection attached to the session shown (else to the next one
    // opened), the composer to be focused.
    Q_INVOKABLE void ask();
    [[nodiscard]] bool focusAsked() const noexcept { return m_focusAsked; }
    Q_INVOKABLE void focusTaken();
    void setCurrent(qint32 current);
    [[nodiscard]] Chat *currentChat() const;
    // The folder's past sessions, newest first: each {id, agent, title, updated, listed,
    // deletable, named} (SessionList.h) and `when`, its time or date to show.
    [[nodiscard]] QVariantList sessions() const;
    [[nodiscard]] qint32 browsing() const noexcept { return m_browsing; }
    [[nodiscard]] QString browsingName() const { return m_browsingAgent.name; }
    [[nodiscard]] QString browsingIconUrl() const { return m_browsingAgent.iconUrl; }
    [[nodiscard]] QString browsingState() const { return m_browsingState; }
    [[nodiscard]] QString browsingError() const { return m_browsingError; }
    [[nodiscard]] QVariantList agentSessions() const;
    [[nodiscard]] QString browsingAuthState() const;
    [[nodiscard]] QString browsingAccount() const;
    [[nodiscard]] bool browsingCanSignOut() const;
    [[nodiscard]] QVariantList browsingSignInMethods() const;
    [[nodiscard]] bool browsingSigningIn() const noexcept { return m_browsingSigningIn; }

    // The configured agent of `row` (Settings' order) started and its past sessions shown.
    Q_INVOKABLE void browse(qint32 row);
    // Back to the agents: the agent ends unless a tab has it.
    Q_INVOKABLE void stopBrowsing();
    // The browsed agent signed in its way `methodId` (by the agent, or in Terminal until
    // continueSignIn()), or out.
    Q_INVOKABLE void signIn(const QString &methodId);
    Q_INVOKABLE void continueSignIn();
    Q_INVOKABLE void signOut();
    // A new session with the configured agent of `row`, in a new tab shown.
    Q_INVOKABLE void open(qint32 row);
    // The past session `id`, with the agent that had it; its tab if it is open.
    Q_INVOKABLE void load(const QString &id);
    Q_INVOKABLE void close(qint32 index);
    // The agents of the tabs whose turn is under way (Kode asks before quitting).
    [[nodiscard]] QStringList working() const;
    // The past session `id` taken off the list, its agent's included (it keeps it); a tab
    // still open on it keeps it.
    Q_INVOKABLE void forget(const QString &id);
    // The past session `id` deleted on its agent (session/delete; its tab closed), else
    // taken off the list.
    Q_INVOKABLE void remove(const QString &id);

signals:
    void currentChanged();
    void followChanged();
    void focusAskedChanged();
    void sessionsChanged();
    void workingChanged();
    void browsingChanged();
    // A request about past sessions failed: why.
    void failed(const QString &message);

private:
    void add(const AgentConfig &agent, const Chat::Past &past);
    void askFocus();
    AgentConnection &connectionFor(const AgentConfig &agent);
    void sessionDeleted(const QString &agent, const QString &id);
    void browsed(AgentConnection &connection, quint64 held);
    void setBrowsingState(const QString &state, const QString &error = {});
    [[nodiscard]] AgentConnection *browsed() const;
    void browsedAuthChanged();
    // `connection` kept running, while a request to it waits, until released.
    quint64 hold(const AgentConnection &connection);
    void release(quint64 hold);
    void dropUnused();
    void tabChanged(const Chat *chat);

    std::vector<std::unique_ptr<AgentConnection>> m_connections;
    std::vector<std::unique_ptr<Chat>> m_tabs;
    // Each agent's sessions, as it listed them last (by its name).
    QHash<QString, QVariantList> m_listed;
    QHash<quint64, const AgentConnection *> m_holds;
    AgentConfig m_browsingAgent;
    QUrl m_folder;
    // Ask Agent's selection, while no session is shown: the next one opened gets it.
    std::optional<Attachment> m_asked;
    QString m_browsingState;
    QString m_browsingError;
    quint64 m_holdSerial{0};
    // The hold on the agent being browsed; 0: none.
    quint64 m_browsingHold{0};
    qint32 m_browsing{-1};
    qint32 m_current{-1};
    bool m_browsingSigningIn{false};
    bool m_focusAsked{false};
};

} // namespace kode::plugins::agents
