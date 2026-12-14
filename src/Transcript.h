#pragma once

#include <QAbstractListModel>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>
#include <QVariant>

#include <optional>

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
    // ⌘F (A14): the rows holding what find() looks for, the one shown (an index into them, -1:
    // none) and its row; findError: why an expression cannot be searched for.
    Q_PROPERTY(QList<qint32> found READ found NOTIFY foundChanged)
    Q_PROPERTY(qint32 foundCurrent READ foundCurrent NOTIFY foundChanged)
    Q_PROPERTY(qint32 foundRow READ foundRow NOTIFY foundChanged)
    Q_PROPERTY(QString findError READ findError NOTIFY foundChanged)
public:
    enum Role : quint16 {
        // "user", "agent", "thought", "tool", "plan", "permission", "edit" (a file the agent
        // writes, to review), "elicitation" (the agent's form or link, A7), "notice", "stats"
        // (a turn's); A10: "compaction" (the context compacted), "subagent" (a child session the
        // agent made), "message" (one session's to another: to or from a subagent).
        KindRole = Qt::UserRole + 1,
        TextRole,
        TitleRole,
        // A tool call's: pending, in_progress, completed, failed, cancelled; a permission's:
        // pending, answered, cancelled; an edit's: pending, accepted, rejected, partial (some of its
        // changes accepted in Kode's review), cancelled; a turn's stats: undoable (its edits can be
        // undone), undoing, undone; an
        // elicitation's: pending, accepted, declined, cancelled, opened (its link, until the agent
        // says it is done), completed; a notice's: its severity (info, warning, error; empty:
        // Kode's own); a compaction's: in_progress, completed, failed, cancelled; a subagent's: its
        // state (running, idle, requires_action, unknown).
        StatusRole,
        // A tool call's kind: read, edit, delete, move, search, execute, think, fetch, other.
        ToolKindRole,
        // A tool call's content as text: its output, the files it edits, its terminal's output;
        // an edit's lines added and removed; an elicitation's link; a notice's description; a
        // compaction's summary; a message's direction ("to", "from"); an undone turn's files not
        // restored.
        DetailRole,
        // A plan's entries ({content, priority, status}); a permission's options ({optionId, name,
        // kind}); an elicitation's fields (Elicitation.h).
        EntriesRole,
        // A tool call's or a permission's change to a file can be shown (a diff in its content).
        ReviewableRole,
        // An elicitation's values by field name, and what is wrong with them.
        ValuesRole,
        ErrorRole,
        // A subagent's session: a subagent's own, a tool call's (its content's "session"), a
        // message's other end.
        SessionRole,
        // A tool call's places: each {path, line} (line 0-based, -1: none).
        LocationsRole,
    };
    // A change to a file as an agent's diff tells it: a snippet or the whole file.
    struct Change {
        QString path;
        QString before;
        QString after;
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
        // A tool call's terminal (terminal/create's id).
        QString terminal;
        QVariantList entries;
        QVariantMap values;
        QString error;
        // An elicitation asked as a permission (Qwen Code's questions): the option that answers it.
        QString answerOption;
        QString session;
        QVariantList locations;
        Change change;
    };

    explicit Transcript(QObject *parent = nullptr);

    // The session it shows: a message is "to" another or "from" one by it.
    void setSessionId(const QString &sessionId) { m_sessionId = sessionId; }
    // The request asked by `requestId`, still asked, cancelled by the agent ($/cancel_request:
    // A10): its kind ("permission", "edit", "elicitation"), empty when none.
    [[nodiscard]] QString cancelRequest(const QVariant &requestId);

    [[nodiscard]] int rowCount(const QModelIndex &parent) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] QString title() const { return m_title; }
    [[nodiscard]] QList<qint32> found() const { return m_found; }
    [[nodiscard]] qint32 foundCurrent() const noexcept { return m_foundCurrent; }
    [[nodiscard]] qint32 foundRow() const;
    [[nodiscard]] QString findError() const { return m_findError; }
    // Looks for `text` in the items (their text, title, output, plan entries), the last one
    // shown; followed as items come and change. Empty: no search.
    Q_INVOKABLE void find(const QString &text, bool caseSensitive, bool regularExpression);
    Q_INVOKABLE void findNext();
    Q_INVOKABLE void findPrevious();
    // The conversation as Markdown (A14's export): the prompts and messages under who wrote
    // them (`agent`'s name), thoughts quoted, tool calls by title with their output fenced,
    // plans as task lists, what was asked and answered in italics.
    [[nodiscard]] QString markdown(const QString &agent) const;
    [[nodiscard]] const QList<Item> &items() const noexcept { return m_items; }

    // The change of a tool call or a permission (its tool call's), if it has one.
    [[nodiscard]] std::optional<Change> changeAt(qint32 row) const;
    // A session/update's `update`.
    void apply(const QJsonObject &update);
    // `attached`: what was sent along, by label.
    // `images`: the images sent along, shown under it (entries) as stacks: {thumbnails (at most 5),
    // count}, a video's frames one.
    void addUser(const QString &text, const QStringList &attached = {}, const QVariantList &images = {});
    void addNotice(const QString &text);
    // A turn's stats; `turn` its id, `undoable`: its edits can be undone (A13).
    void addStats(const QString &text, const QString &turn = {}, bool undoable = false);
    // The stats of `turn`: its edits being undone or undone (`detail`: what was not restored).
    void setTurnStatus(const QString &turn, const QString &status, const QString &detail = {});
    // A session/request_permission: its JSON-RPC id, the tool call it is for, its options.
    void addPermission(const QVariant &requestId, const QJsonObject &toolCall, const QJsonArray &options);
    // The permission of `row` answered with the option named `name`; its request's id.
    [[nodiscard]] QVariant answerPermission(qint32 row, const QString &name);
    // A file the agent writes (fs/write_text_file's request): its path, its lines changed.
    void addEdit(const QVariant &requestId, const QString &path, const QString &summary, bool review);
    // The edit of `row` accepted or rejected; its request's id.
    [[nodiscard]] QVariant answerEdit(qint32 row, bool accepted);
    // The pending edit asked by `requestId` answered as `status` (accepted, rejected, partial):
    // Kode's review (A13); false: none waits.
    bool answerEditOf(const QVariant &requestId, const QString &status);
    [[nodiscard]] QVariant requestIdAt(qint32 row) const;
    // elicitation/create (A7): its request's id, message, title, form fields or link (and its
    // elicitationId).
    void addElicitation(
        const QVariant &requestId,
        const QString &message,
        const QString &title,
        const QVariantList &fields,
        const QString &url,
        const QString &elicitationId
    );
    // The elicitation of `row`, while it waits for an answer.
    [[nodiscard]] std::optional<Item> pendingElicitation(qint32 row) const;
    void setElicitationValue(qint32 row, const QString &name, const QVariant &value);
    void setElicitationError(qint32 row, const QString &error);
    // Qwen Code's questions, asked as a permission (session/request_permission with
    // toolCall._meta.qwenQuestions): an elicitation's card, answered with `answerOption`.
    [[nodiscard]] static bool asksQuestions(const QJsonObject &toolCall);
    // The elicitation of `row` answered (accepted, declined, cancelled, opened); its request's id.
    [[nodiscard]] QVariant answerElicitation(qint32 row, const QString &status);
    // elicitation/complete: the link it opened is done.
    void completeElicitation(const QString &elicitationId);
    // The tool calls showing terminal `id`: its output.
    void setTerminalOutput(const QString &id, const QString &output);
    // The request ids of what a stopped turn left asking.
    struct Cancelled {
        QVariantList permissions;
        QVariantList edits;
        QVariantList elicitations;
    };
    // The turn stopped: its tool calls still running cancelled, the permissions, the edits to
    // review and the elicitations still asked too.
    [[nodiscard]] Cancelled cancelTurn();
    void clear();

signals:
    void titleChanged();
    void foundChanged();
    // A running tool call reached a new place (A11: Follow), line 0-based or -1.
    void placeReached(const QString &path, qint32 line);

private:
    void appendChunk(const QString &kind, const QJsonObject &update);
    void updateTool(const QJsonObject &update, bool added);
    void setPlan(const QJsonArray &entries);
    // plan_update: a plan by its id, items or Markdown; plan_removed.
    void updatePlan(const QJsonObject &plan);
    void removePlan(const QString &planId);
    void addAgentNotice(const QJsonObject &notice);
    void updateCompaction(const QJsonObject &update, bool chunk);
    void updateSubagent(const QJsonObject &update);
    void updateMessage(const QJsonObject &update, bool chunk);
    // The row of the item of `kind` with `id`, the last one; -1: none.
    [[nodiscard]] qsizetype rowOf(const QString &kind, const QString &id) const;
    void append(Item item);
    void changed(qsizetype row);
    [[nodiscard]] bool holds(const Item &item) const;
    void refind();

    QList<Item> m_items;
    QString m_title;
    QString m_sessionId;
    QList<qint32> m_found;
    QRegularExpression m_find;
    QString m_findError;
    qint32 m_foundCurrent{-1};
};

// A content block as text: its text, a link's name, an embedded resource's URI.
[[nodiscard]] QString contentText(const QJsonObject &block);

} // namespace kode::plugins::agents
