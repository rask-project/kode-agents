#pragma once

#include "AgentConnection.h"
#include "McpServers.h"
#include "PromptContext.h"
#include "SessionOptions.h"
#include "Terminal.h"
#include "Transcript.h"

#include <Kode/Sdk/JsonRpc.h>
#include <Kode/Sdk/Notification.h>
#include <Kode/Sdk/Types.h>

#include <QElapsedTimer>
#include <QObject>

#include <QUrl>
#include <QVariant>
#include <QtQmlIntegration/qqmlintegration.h>
#include <optional>

#include <QPointer>

#include <expected>
#include <functional>

#include <map>
#include <memory>
#include <vector>

namespace kode::plugins::agents
{

// The transcript, as Chat.transcript in QML.
struct TranscriptForeign {
    Q_GADGET
    QML_FOREIGN(kode::plugins::agents::Transcript)
    QML_ANONYMOUS
};

// One session with an agent over the ACP (docs/AGENTS.md, stage A2), a tab
// of the Agent page: opened on its agent's connection once it is ready (new,
// or a past one loaded), the user's prompts, the agent's updates into the
// transcript, its permission requests answered from the page, its settings
// and commands.
class Chat : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("ChatTabs make them.")
    // starting, ready, busy (a turn), authenticate (the agent asks to sign in), signingIn (in
    // Terminal, until Continue), failed.
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    // The agent's name in Settings, its icon.
    Q_PROPERTY(QString agentName READ agentName CONSTANT)
    Q_PROPERTY(QString iconUrl READ iconUrl CONSTANT)
    // The agent's title for the session, else its first prompt's line; empty: none yet.
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    // The ways the agent offers to sign in: each {id, name, description, terminal, args, env}.
    Q_PROPERTY(QVariantList authMethods READ authMethods NOTIFY stateChanged)
    Q_PROPERTY(kode::plugins::agents::Transcript *transcript READ transcript CONSTANT)
    // The session's settings (model, mode, thought level…): each {id, name, description,
    // category, currentValue, currentName, options: [{value, name, description}]}.
    Q_PROPERTY(QVariantList options READ options NOTIFY optionsChanged)
    // The agent's commands, typed as /name: each {name, description, hint}.
    Q_PROPERTY(QVariantList commands READ commands NOTIFY commandsChanged)
    // The context in use and the session's cost ("45k of 200k · $0.42"); empty: not told.
    Q_PROPERTY(QString usage READ usage NOTIFY usageChanged)
    // Its conversation in view in an active window (the page's): what waits for the user is told
    // only when not (A14), and the status bar's word of it goes once it is.
    Q_PROPERTY(bool watched READ watched WRITE setWatched NOTIFY watchedChanged)
    // Prompts sent while a turn runs (A14), sent in order as turns end; a Stop keeps them.
    Q_PROPERTY(QStringList queued READ queued NOTIFY queuedChanged)
    // What the next prompt sends along, by label.
    Q_PROPERTY(QStringList attachments READ attachments NOTIFY attachmentsChanged)
    // A12: the folder's files matching what follows an `@` in the composer, best first: each
    // {url, name, path} (path relative to the folder).
    Q_PROPERTY(QVariantList mentions READ mentions NOTIFY mentionsChanged)
    // The first of them is the document in view, sent along unless removed.
    Q_PROPERTY(bool viewAttached READ viewAttached NOTIFY attachmentsChanged)
    // Each one's SF Symbol, and an image's thumbnail (a data: URL; empty for the rest).
    Q_PROPERTY(QStringList attachmentIcons READ attachmentIcons NOTIFY attachmentsChanged)
    // Each chip's images as a stack: {thumbnails (at most 5, spread over them), count}.
    Q_PROPERTY(QVariantList attachmentStacks READ attachmentStacks NOTIFY attachmentsChanged)
    // Images and audio files being read (on a worker), and why the last one was not attached.
    Q_PROPERTY(qint32 preparing READ preparing NOTIFY attachmentsChanged)
    Q_PROPERTY(QString attachmentError READ attachmentError NOTIFY attachmentsChanged)
    // The agent takes images, audio in a prompt (A8).
    Q_PROPERTY(bool takesImages READ takesImages NOTIFY stateChanged)
    Q_PROPERTY(bool takesAudio READ takesAudio NOTIFY stateChanged)
public:
    // A past session to open: its id, and the title the plugin kept (`named`: the user's).
    struct Past {
        QString id;
        QString title;
        bool named{false};
    };

    // A session of `connection`'s agent in `folder`: `past`'s, else (no id) a new one.
    Chat(AgentConnection &connection, QUrl folder, Past past, QObject *parent = nullptr);
    ~Chat() override;
    Chat(const Chat &) = delete;
    Chat &operator=(const Chat &) = delete;
    Chat(Chat &&) = delete;
    Chat &operator=(Chat &&) = delete;

    [[nodiscard]] QString state() const { return m_state; }
    [[nodiscard]] QString error() const { return m_error; }
    [[nodiscard]] QString agentName() const;
    [[nodiscard]] QString iconUrl() const;
    [[nodiscard]] QString title() const { return m_title; }
    [[nodiscard]] QVariantList authMethods() const;
    [[nodiscard]] Transcript *transcript() { return &m_transcript; }
    [[nodiscard]] QVariantList options() const { return m_options; }
    [[nodiscard]] QVariantList commands() const { return m_commands; }
    [[nodiscard]] QString usage() const { return m_usage; }
    [[nodiscard]] QStringList attachments() const;
    [[nodiscard]] bool viewAttached() const { return inView().has_value(); }
    [[nodiscard]] QStringList attachmentIcons() const;
    [[nodiscard]] QVariantList attachmentStacks() const;
    [[nodiscard]] qint32 preparing() const noexcept { return m_preparing; }
    [[nodiscard]] QString attachmentError() const { return m_attachmentError; }
    [[nodiscard]] bool takesImages() const;
    [[nodiscard]] bool takesAudio() const;
    [[nodiscard]] const AgentConnection *connection() const { return m_connection; }
    [[nodiscard]] QString sessionId() const { return m_sessionId; }
    [[nodiscard]] bool watched() const noexcept { return m_watched; }
    [[nodiscard]] QStringList queued() const { return m_queued; }
    // A queued prompt's new text; empty takes it out.
    Q_INVOKABLE void editQueued(qint32 index, const QString &text);
    // A queued prompt sent now (after a Stop), when no turn runs.
    Q_INVOKABLE void sendQueued(qint32 index);
    // The conversation as Markdown (A14's export).
    [[nodiscard]] Q_INVOKABLE QString markdown() const;
    // Saving it failed: a notice says why.
    Q_INVOKABLE void exportFailed(const QString &error);
    void setWatched(bool watched);
    // What its notifications are tagged with (Chats::activate() finds it again).
    [[nodiscard]] QString notificationTag() const;

    Q_INVOKABLE void send(const QString &text);
    // The active document ("document"), its selection ("selection") or its problems
    // ("problems") sent with the next prompt; nothing when there are none.
    Q_INVOKABLE void attach(const QString &kind);
    Q_INVOKABLE void removeAttachment(qint32 index);
    // Images and audio files (dropped, chosen), each read on a worker; what is not one, or not
    // taken by the agent, refused with why.
    // Images and audio as their bytes (A8), any other file as a link (A12: dropped from the
    // Finder or the sidebar).
    Q_INVOKABLE void attachFiles(const QList<QUrl> &urls);
    // `@` (A12): the files matching `query` into `mentions`; one chosen attached as a link.
    Q_INVOKABLE void findMentions(const QString &query);
    Q_INVOKABLE void mention(const QUrl &file);
    [[nodiscard]] const QVariantList &mentions() const noexcept { return m_mentions; }
    // Ask Agent (A12): what is attached, replacing the same of the same file.
    void addAttachment(Attachment attachment);
    // The active split's selection, else nothing.
    [[nodiscard]] static std::optional<Attachment> activeSelection();
    // ⌘V in the composer: the clipboard's image or media files attached; false: none there (the
    // text is pasted as usual).
    Q_INVOKABLE bool pasteMedia();
    Q_INVOKABLE void cancel();
    // The session's title set by the user: the agent's (session/set_title) where it
    // offers, else the plugin's; the agent's own titles no longer replace it.
    Q_INVOKABLE void rename(const QString &title);
    // Signed in the agent's way `methodId`: by the agent, or in Terminal (A6).
    Q_INVOKABLE void authenticate(const QString &methodId);
    // Signed in in Terminal: the session asked again; or back to the ways.
    Q_INVOKABLE void continueSignIn();
    Q_INVOKABLE void cancelSignIn();
    // The permission of the transcript's `row` answered with its option `optionId`.
    Q_INVOKABLE void answerPermission(qint32 row, const QString &optionId, const QString &name);
    // An elicitation's card (A7): a field's value as typed or chosen; Accept (checked against
    // its schema: what is wrong shown on the card), Decline, Cancel; a link's: its URL to open
    // (http and https alone), the card then waiting for the agent.
    Q_INVOKABLE void setElicitationValue(qint32 row, const QString &name, const QVariant &value);
    Q_INVOKABLE void acceptElicitation(qint32 row);
    Q_INVOKABLE void declineElicitation(qint32 row);
    Q_INVOKABLE void cancelElicitation(qint32 row);
    [[nodiscard]] Q_INVOKABLE QString openElicitation(qint32 row);
    // The session's option `id` set to `value`.
    Q_INVOKABLE void setOption(const QString &id, const QString &value);
    // The commands the prompt being typed may complete.
    [[nodiscard]] Q_INVOKABLE QVariantList commandsMatching(const QString &text) const;
    // The edit of the transcript's `row`: reviewed change by change in Kode's diff view (its Done
    // writes the changes accepted, A13), made, or refused.
    Q_INVOKABLE void reviewEdit(qint32 row) const;
    Q_INVOKABLE void acceptEdit(qint32 row);
    // The change of a tool call or a permission in the transcript's `row`, in Kode's diff
    // view: the whole file where its text is found there, else as the agent told it.
    Q_INVOKABLE void reviewChange(qint32 row);
    // A tool call's place in the editor (line 0-based, -1: the file only).
    Q_INVOKABLE void openLocation(const QString &path, qint32 line) const;
    // Follow (A11): each new place of a running tool call previewed in the editor.
    void setFollow(bool follow) noexcept { m_follow = follow; }
    Q_INVOKABLE void rejectEdit(qint32 row);
    // The turn of the stats in `row` undone (A13): each file it changed back to its text before
    // the turn, while it is as the turn left it; the others listed as not restored.
    Q_INVOKABLE void undoTurn(qint32 row);

    // A subagent's conversation (A10: a child session of this one's agent, its updates as the
    // main one's), null when unknown; and a session's name: a subagent's title, else the agent's.
    [[nodiscard]] Q_INVOKABLE kode::plugins::agents::Transcript *subagent(const QString &sessionId);
    [[nodiscard]] Q_INVOKABLE QString sessionName(const QString &sessionId) const;

    // From the connection: a session/update's `update` (of this session or one of its
    // subagents'), a session/request_permission.
    void sessionUpdate(const QString &sessionId, const QJsonObject &update);
    // $/cancel_request: the request still asked on the page answered as cancelled; false: not
    // one of this chat's.
    bool requestCancelled(const QVariant &requestId);
    void permissionRequested(const QVariant &id, const QJsonObject &request);
    // From the connection: elicitation/create and elicitation/complete (A7).
    void elicitationRequested(const QVariant &id, const QJsonObject &request);
    void elicitationCompleted(const QString &elicitationId);
    // From the connection: fs/* and terminal/*.
    void clientRequest(const QVariant &id, const QString &method, const QJsonObject &params);

signals:
    void stateChanged();
    void titleChanged();
    // The folder's past sessions changed (this one kept or retitled).
    void remembered();
    void optionsChanged();
    void commandsChanged();
    void usageChanged();
    void watchedChanged();
    void queuedChanged();
    void attachmentsChanged();
    void mentionsChanged();

private:
    void placeReached(const QString &path, qint32 line) const;
    // `read` on a worker, its attachment added here (unless this chat is gone by then).
    void prepare(std::function<std::expected<QList<Attachment>, QString>()> read);
    [[nodiscard]] static QList<Attachment> one(Attachment attachment) { return {std::move(attachment)}; }
    void endElicitation(qint32 row, const QString &status, const QString &action);
    void connectionChanged();
    // The servers' sign-ins renewed first, then requestSession().
    void openSession();
    void requestSession(const QList<McpServer> &mcpServers);
    void openingEnded();
    [[nodiscard]] QString openingMethod() const;
    void sessionOpened(const QJsonObject &result);
    // A session/update that is not the conversation's; false: it is.
    bool applySessionUpdate(const QJsonObject &update);
    void countWriting(const QJsonObject &update);
    void turnEnded(const QJsonObject &result);
    void promptAnswered(const std::expected<QJsonValue, sdk::JsonRpc::Error> &answer);
    // The agent waits for the user (a turn's end, a permission, a write to review, a question, a
    // sign-in) while the user is elsewhere: the status bars and the system told.
    void tell(const QString &title, const QString &body);
    void replaceConfigOptions(const QJsonArray &configOptions);
    void setOptions(QVariantList options);
    void setState(const QString &state, const QString &error = {});
    void setTitle(const QString &title);
    // The document in view, unless removed or attached already.
    [[nodiscard]] std::optional<Attachment> inView() const;
    [[nodiscard]] QList<Attachment> allAttachments() const;
    // What the composer shows: an attachment each, a video's frames one (named by the video).
    [[nodiscard]] QList<Attachment> chips() const;
    // The folder is on a host (ssh://), where the agent runs.
    [[nodiscard]] bool remote() const;
    // A video's file copied to the folder's host, its link then to the copy (data: its bytes).
    void copyToHost();
    void remember();
    // A file the agent writes, until it is made or refused.
    struct PendingWrite {
        QVariant requestId;
        QUrl url;
        QString before;
        QString after;
        // The file was there (else the write makes it).
        bool existed{true};
    };
    // A file a turn changed: its text before the turn's first change to it, and as the turn left
    // it (read when it ends).
    struct TurnFile {
        QUrl url;
        QString before;
        std::optional<QString> after;
        // The file was there before the turn (else undoing it trashes it).
        bool existed{true};
        // `after` read (none: the turn left no file).
        bool settled{false};
    };
    // A turn being undone: its files still being restored, those that were not.
    struct Undoing {
        QStringList notRestored;
        qsizetype waiting{0};
    };

    void readFile(const QVariant &id, const QJsonObject &params);
    void writeFile(const QVariant &id, const QJsonObject &params);
    void write(const PendingWrite &pending);
    // `text` into `url`'s open document as one undo step (only the lines that change), else
    // written to the file; `done(std::expected<void, QString>)` then.
    template <typename Done> void replaceText(const QUrl &url, const QString &text, const Done &done);
    // Kode's review of a pending write done: the changes accepted written, the agent told the rest.
    void reviewCompleted(const QUrl &file, const QString &text, const QList<sdk::LineChange> &rejected);
    // The running turn's first change to `url`: its text before.
    void recordChange(const QUrl &url, const QString &before, bool existed);
    // A tool call's edit made by the agent itself (a completed one with a diff), recorded so.
    void recordToolEdit(const QJsonObject &update);
    // The turn's files as it left them, read for undoing it.
    void snapshotTurn(qint32 turn);
    // Once all of a turn's files are read: those it left unchanged dropped, nothing left: not undoable.
    void settleTurn(qint32 turn);
    void restoreFile(qint32 turn, const TurnFile &file);
    void fileRestored(qint32 turn, const QString &name, bool restored);
    void terminalRequest(const QVariant &id, const QString &method, const QJsonObject &params);
    void createTerminal(const QVariant &id, const QJsonObject &params);
    void respond(const QVariant &id, const QJsonValue &result) const;
    void refuse(const QVariant &id, const QString &message) const;
    [[nodiscard]] Terminal *terminal(const QString &id) const;
    [[nodiscard]] sdk::JsonRpc *rpc() const;
    [[nodiscard]] QString cwd() const;

    QPointer<AgentConnection> m_connection;
    sdk::Notification m_finished;
    std::vector<std::unique_ptr<Terminal>> m_terminals;
    Transcript m_transcript;
    // The subagents' conversations, by session.
    std::map<QString, std::unique_ptr<Transcript>> m_subagents;
    QElapsedTimer m_turn;
    // The turn's writing, timed by m_turn.
    WritingMeter m_writing;
    QVariantList m_options;
    QVariantList m_commands;
    QVariantList m_mentions;
    QList<Attachment> m_attachments;
    // The document in view the user removed, until another is in view.
    QUrl m_viewRemoved;
    QList<PendingWrite> m_writes;
    // The running turn's files, then each ended turn's by its number (its stats' id).
    QList<TurnFile> m_turnFiles;
    std::map<qint32, QList<TurnFile>> m_turns;
    std::map<qint32, Undoing> m_undoing;
    QUrl m_folder;
    QString m_state;
    QString m_error;
    QString m_title;
    QString m_sessionId;
    QStringList m_queued;
    // The session to load; empty: a new one.
    QString m_loadId;
    QString m_usage;
    QString m_attachmentError;
    qint32 m_terminalSerial{0};
    qint32 m_turnCount{0};
    qint32 m_preparing{0};
    bool m_opening{false};
    bool m_follow{false};
    // The title is the user's.
    bool m_named{false};
    bool m_watched{false};
};

// The folder's past sessions, newest first: each {id, agent, title, updated}.
[[nodiscard]] QVariantList pastSessions(const QUrl &folder);
// The past session `id` taken off the folder's list (the agent keeps its own).
void forgetSession(const QUrl &folder, const QString &id);
// The past sessions taken off the folder's list that an agent still lists (it does not delete
// them): left out of it, until one is used again.
[[nodiscard]] QStringList hiddenSessions(const QUrl &folder);
void setSessionHidden(const QUrl &folder, const QString &id, bool hidden);

} // namespace kode::plugins::agents
