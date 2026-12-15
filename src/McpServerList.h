#pragma once

#include "McpServers.h"
#include "McpSignIn.h"

#include <QAbstractListModel>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

#include <memory>

namespace kode::plugins::agents
{

// Settings > Plugins > Agents > MCP Servers (docs/AGENTS.md, stage A9): the
// servers given to the agents' sessions. One is edited at a time as a draft
// — a new one (Add) or a copy of a row — kept only when saved; a secret
// header's value goes to the Keychain, never to the settings.
class McpServerList : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool editing READ isEditing NOTIFY editingChanged)
    // The row the draft came from; -1 for a new server.
    Q_PROPERTY(qint32 editedRow READ editedRow NOTIFY editingChanged)
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY draftChanged)
    // "stdio", "http" or "sse".
    Q_PROPERTY(QString type READ type WRITE setType NOTIFY draftChanged)
    Q_PROPERTY(QString command READ command WRITE setCommand NOTIFY draftChanged)
    Q_PROPERTY(QString arguments READ arguments WRITE setArguments NOTIFY draftChanged)
    Q_PROPERTY(QString url READ url WRITE setUrl NOTIFY draftChanged)
    Q_PROPERTY(QStringList environment READ environment NOTIFY draftChanged)
    // The agents it is for, by name; empty: all.
    Q_PROPERTY(QStringList agents READ agents NOTIFY draftChanged)
    // Each {name, value, secret, stored}: `stored`, a secret one's value is in the Keychain
    // (its value field left empty: typing one replaces it).
    Q_PROPERTY(QVariantList headers READ headers NOTIFY draftChanged)
    Q_PROPERTY(bool savable READ isSavable NOTIFY draftChanged)
    // The agents configured, by name, as the draft started.
    Q_PROPERTY(QStringList agentNames READ agentNames NOTIFY editingChanged)
    Q_PROPERTY(QString error READ error NOTIFY draftChanged)
    // The saved http or sse server's sign-in, made by Kode for every agent: "" (none to make:
    // stdio, or not saved yet), "signedOut", "signingIn" or "signedIn".
    Q_PROPERTY(QString signInState READ signInState NOTIFY signInChanged)
    Q_PROPERTY(QString signInError READ signInError NOTIFY signInChanged)
public:
    enum Role : quint16 {
        NameRole = Qt::UserRole + 1,
        TypeRole,
        // Its command line or its URL, and the agents it is for.
        DetailRole,
        AgentsRole,
    };

    explicit McpServerList(QObject *parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex &parent) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] bool isEditing() const noexcept { return m_editing; }
    [[nodiscard]] qint32 editedRow() const noexcept { return m_editedRow; }
    [[nodiscard]] QString name() const { return m_draft.name; }
    [[nodiscard]] QString type() const { return m_draft.type; }
    [[nodiscard]] QString command() const { return m_draft.command; }
    [[nodiscard]] QString arguments() const { return m_draft.arguments; }
    [[nodiscard]] QString url() const { return m_draft.url; }
    [[nodiscard]] QStringList environment() const { return m_draft.environment; }
    [[nodiscard]] QStringList agents() const { return m_draft.agents; }
    [[nodiscard]] QVariantList headers() const;
    [[nodiscard]] bool isSavable() const;
    [[nodiscard]] QString error() const { return m_error; }
    [[nodiscard]] QStringList agentNames() const;
    [[nodiscard]] QString signInState() const;
    [[nodiscard]] QString signInError() const { return m_signInError; }

    void setName(const QString &name);
    void setType(const QString &type);
    void setCommand(const QString &command);
    void setArguments(const QString &arguments);
    void setUrl(const QString &url);

    Q_INVOKABLE void add();
    Q_INVOKABLE void edit(qint32 row);
    Q_INVOKABLE void setCommandFile(const QUrl &file);
    // One NAME=value a line, blank lines left out.
    Q_INVOKABLE void setEnvironmentText(const QString &lines);
    // For all agents, or for `agent` too or no longer.
    Q_INVOKABLE void setForAllAgents(bool all);
    Q_INVOKABLE void setForAgent(const QString &agent, bool on);
    Q_INVOKABLE void addHeader();
    Q_INVOKABLE void setHeader(qint32 index, const QString &name, const QString &value, bool secret);
    Q_INVOKABLE void removeHeader(qint32 index);
    Q_INVOKABLE void save();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void removeEdited();
    // In the browser; again over a sign-in made.
    Q_INVOKABLE void signIn();
    Q_INVOKABLE void signOut();

    // The servers as kept, for a session.
    [[nodiscard]] static QList<McpServer> stored();
    // A secret header's value, from the Keychain.
    [[nodiscard]] static QString secret(const QString &key);

signals:
    void editingChanged();
    void draftChanged();
    void signInChanged();

private:
    struct DraftHeader {
        McpServer::Header header;
        // A secret one's value already in the Keychain, under the server's saved name.
        bool stored{false};
    };

    void startEditing(qint32 row, McpServer draft);
    void stopEditing();
    void store() const;
    // The draft's secret values into the Keychain (moved there from `oldName`'s on a rename);
    // what failed, else empty.
    [[nodiscard]] QString storeSecrets(const QString &oldName);
    void removeSecrets(const McpServer &server) const;
    // The saved server's sign-in kept for its new name, dropped for a new URL or transport.
    void moveSignIn(const McpServer &before) const;
    void signInFinished(const QString &server, std::expected<McpToken, QString> token);
    void readSignIn();

    QList<McpServer> m_servers;
    McpServer m_draft;
    QList<DraftHeader> m_headers;
    std::unique_ptr<McpSignIn> m_signIn;
    QString m_error;
    QString m_signInError;
    qint32 m_editedRow{-1};
    bool m_editing{false};
    bool m_signedIn{false};
};

} // namespace kode::plugins::agents
