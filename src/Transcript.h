#pragma once

#include <QAbstractListModel>
#include <QJsonObject>
#include <QVariant>

namespace kode::plugins::agents
{

// A session's conversation (docs/AGENTS.md, stage A2), as the agent streams
// it (session/update): the user's and the agent's messages, its thoughts,
// its tool calls as they progress, its plan, the permissions it asks for.
// Chunks of one message join it; a tool call is updated by its id; a plan
// replaces the one of the same turn.
class Transcript : public QAbstractListModel
{
    Q_OBJECT
    // The session's title, from the agent (session_info_update); empty: none.
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
public:
    enum Role : quint16 {
        // "user", "agent", "thought", "tool", "plan", "permission", "notice", "stats" (a turn's).
        KindRole = Qt::UserRole + 1,
        TextRole,
        TitleRole,
        // A tool call's: pending, in_progress, completed, failed, cancelled; a permission's:
        // pending, answered, cancelled.
        StatusRole,
        // A tool call's kind: read, edit, delete, move, search, execute, think, fetch, other.
        ToolKindRole,
        // A tool call's content as text: its output, the files it edits.
        DetailRole,
        // A plan's entries ({content, priority, status}); a permission's options ({optionId, name, kind}).
        EntriesRole,
    };

    struct Item {
        QVariant requestId;
        QString kind;
        QString text;
        // A message's messageId, a tool call's toolCallId.
        QString id;
        QString title;
        QString status;
        QString toolKind;
        QString detail;
        QVariantList entries;
    };

    explicit Transcript(QObject *parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex &parent) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] QString title() const { return m_title; }
    [[nodiscard]] const QList<Item> &items() const noexcept { return m_items; }

    // A session/update's `update`.
    void apply(const QJsonObject &update);
    void addUser(const QString &text);
    void addNotice(const QString &text);
    void addStats(const QString &text);
    // A session/request_permission: its JSON-RPC id, the tool call it is for, its options.
    void addPermission(const QVariant &requestId, const QJsonObject &toolCall, const QJsonArray &options);
    // The permission of `row` answered with the option named `name`; its request's id.
    [[nodiscard]] QVariant answerPermission(qint32 row, const QString &name);
    // The turn stopped: its tool calls still running cancelled, the permissions still asked too;
    // their request ids.
    [[nodiscard]] QVariantList cancelTurn();
    void clear();

signals:
    void titleChanged();

private:
    void appendChunk(const QString &kind, const QJsonObject &update);
    void updateTool(const QJsonObject &update, bool added);
    void setPlan(const QJsonArray &entries);
    void append(Item item);
    void changed(qsizetype row);

    QList<Item> m_items;
    QString m_title;
};

// A content block as text: its text, a link's name, an embedded resource's URI.
[[nodiscard]] QString contentText(const QJsonObject &block);

} // namespace kode::plugins::agents
