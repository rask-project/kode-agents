#include "Chat.h"

#include "AgentConfig.h"
#include "ClientFiles.h"
#include "Elicitation.h"
#include "McpServers.h"
#include "McpTokens.h"
#include "Media.h"
#include "SessionList.h"
#include "SessionOptions.h"

#include <Kode/Sdk/Diff.h>
#include <Kode/Sdk/DocumentRef.h>
#include <Kode/Sdk/Files.h>
#include <Kode/Sdk/JsonRpc.h>
#include <Kode/Sdk/Secrets.h>
#include <Kode/Sdk/ViewRef.h>
#include <Kode/Sdk/Workspace.h>

#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMimeData>
#include <QQmlEngine>
#include <QSettings>
#include <QThreadPool>
#include <QUrl>

#include <algorithm>
#include <utility>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

// The folders' past sessions: a JSON object, each folder's URL to its sessions, newest first.
constexpr auto kSessionsKey = "plugins/agents/settings/sessions";
constexpr qsizetype kSessionsKept{20};
// The sessions taken off the list: a JSON object, each folder's URL to their ids, newest last.
constexpr auto kHiddenKey = "plugins/agents/settings/hiddenSessions";
constexpr qsizetype kHiddenKept{200};
constexpr qint64 kRefused{-32000};
constexpr qint64 kInvalidParams{-32602};
// The ACP's error for a session the agent needs a sign-in for.
constexpr qint64 kAuthRequired{-32000};
// JSON-RPC's "request cancelled" ($/cancel_request).
constexpr qint64 kRequestCancelled{-32800};
// The files an `@` offers.
constexpr qint32 kMentions{12};

// The document open on `url` with its text read; none: the file is read or written.
sdk::DocumentRef *openDocument(const QUrl &url)
{
    const sdk::Workspace *const workspace{sdk::Workspace::shared()};
    sdk::DocumentRef *const document{workspace == nullptr ? nullptr : workspace->document(url)};
    return document == nullptr || document->loading() ? nullptr : document;
}

QList<LineRun> runsOf(const QList<sdk::LineChange> &changes)
{
    QList<LineRun> runs;
    runs.reserve(changes.size());
    std::ranges::transform(changes, std::back_inserter(runs), [](const sdk::LineChange &change) {
        return LineRun{
            .before = change.before,
            .beforeCount = change.beforeCount,
            .after = change.after,
            .afterCount = change.afterCount,
        };
    });
    return runs;
}

// A document's problems as lines for the agent: "12:5 error: message [code]".
QString problemLines(const QList<sdk::Problem> &problems)
{
    QStringList lines;
    for (const sdk::Problem &problem : problems) {
        const QString severity{
            problem.severity == sdk::Problem::Error     ? u"error"_s
            : problem.severity == sdk::Problem::Warning ? u"warning"_s
                                                        : u"note"_s
        };
        const QString code{problem.code.isEmpty() ? QString{} : u" ["_s + problem.code + u"]"_s};
        lines.append(
            u"%1:%2 %3: %4%5"_s.arg(problem.line + 1).arg(problem.column + 1).arg(severity, problem.message, code)
        );
    }
    return lines.join(u'\n');
}

// The active view's selection, else nothing.
std::optional<Attachment> selectionOf(const sdk::ViewRef *view)
{
    const sdk::DocumentRef *const document{view == nullptr ? nullptr : view->document()};
    if (document == nullptr || view->selectionEnd() <= view->selectionStart()) {
        return std::nullopt;
    }
    const qint64 start{view->selectionStart()};
    const qint64 end{view->selectionEnd()};
    return Attachment{
        .url = document->url(),
        .name = document->name(),
        .text = document->textRange(start, end - start),
        .firstLine = document->lineAt(start) + 1,
        .lastLine = document->lineAt(end - 1) + 1,
        .kind = Attachment::Kind::Selection,
    };
}

QJsonObject allSessions()
{
    return QJsonDocument::fromJson(QSettings{}.value(kSessionsKey).toString().toUtf8()).object();
}

QJsonObject allHidden()
{
    return QJsonDocument::fromJson(QSettings{}.value(kHiddenKey).toString().toUtf8()).object();
}

// A video's link and frames, side by side.
bool sameVideo(const Attachment &one, const Attachment &other)
{
    return !one.group.isEmpty() && one.group == other.group;
}

// The attachments as the composer shows them: one each, a video's link and frames together.
QList<QList<Attachment>> grouped(const QList<Attachment> &attachments)
{
    QList<QList<Attachment>> groups;
    for (const Attachment &attachment : attachments) {
        if (groups.isEmpty() || !sameVideo(groups.back().back(), attachment)) {
            groups.emplace_back();
        }
        groups.back().append(attachment);
    }
    return groups;
}

// A group's images as a stack: at most kStacked thumbnails spread over them, and how many.
constexpr qsizetype kStacked{5};
QVariantMap stackOf(const QList<Attachment> &group)
{
    QStringList images;
    for (const Attachment &attachment : group) {
        if (!attachment.thumbnail.isEmpty()) {
            images.append(attachment.thumbnail);
        }
    }
    QStringList shown;
    const qsizetype count{std::min(images.size(), kStacked)};
    for (qsizetype i{0}; i < count; ++i) {
        shown.append(images.at(count == 1 ? 0 : i * (images.size() - 1) / (count - 1)));
    }
    return {{u"thumbnails"_s, shown}, {u"count"_s, static_cast<qint32>(images.size())}};
}

// How many frames a video is sent as (Settings > Agents), within bounds.
qint32 videoFramesSetting()
{
    return std::clamp(QSettings{}.value(videoFramesKey, kVideoFrames).toInt(), 1, kMaxVideoFrames);
}

} // namespace

QVariantList pastSessions(const QUrl &folder)
{
    return allSessions().value(folder.toString()).toArray().toVariantList();
}

void forgetSession(const QUrl &folder, const QString &id)
{
    QJsonObject all{allSessions()};
    QJsonArray list(all.value(folder.toString()).toArray());
    const auto found{std::ranges::find_if(list, [&id](const auto &value) {
        return value.toObject().value(u"id"_s).toString() == id;
    })};
    if (found == list.end()) {
        return;
    }
    list.erase(found);
    if (list.isEmpty()) {
        all.remove(folder.toString());
    } else {
        all.insert(folder.toString(), list);
    }
    QSettings{}.setValue(kSessionsKey, QString::fromUtf8(QJsonDocument{all}.toJson(QJsonDocument::Compact)));
}

QStringList hiddenSessions(const QUrl &folder)
{
    return allHidden().value(folder.toString()).toVariant().toStringList();
}

void setSessionHidden(const QUrl &folder, const QString &id, bool hidden)
{
    QStringList ids{hiddenSessions(folder)};
    if (ids.contains(id) == hidden) {
        return;
    }
    if (hidden) {
        ids.append(id);
        ids = ids.mid(std::max<qsizetype>(0, ids.size() - kHiddenKept));
    } else {
        ids.removeAll(id);
    }
    QJsonObject all{allHidden()};
    if (ids.isEmpty()) {
        all.remove(folder.toString());
    } else {
        all.insert(folder.toString(), QJsonArray::fromStringList(ids));
    }
    QSettings{}.setValue(kHiddenKey, QString::fromUtf8(QJsonDocument{all}.toJson(QJsonDocument::Compact)));
}

Chat::Chat(AgentConnection &connection, QUrl folder, Past past, QObject *parent)
    : QObject{parent}
    , m_connection{&connection}
    , m_folder{std::move(folder)}
    , m_state{u"starting"_s}
    , m_title{std::move(past.title)}
    , m_loadId{std::move(past.id)}
    , m_named{past.named}
{
    connect(&m_transcript, &Transcript::titleChanged, this, [this]() {
        if (!m_named) {
            setTitle(m_transcript.title());
        }
    });
    connect(&m_transcript, &Transcript::placeReached, this, &Chat::placeReached);
    connect(&connection, &AgentConnection::stateChanged, this, &Chat::connectionChanged);
    m_finished.setActive(false);
    if (const sdk::Workspace *const workspace{sdk::Workspace::shared()}; workspace != nullptr) {
        connect(workspace, &sdk::Workspace::activeDocumentChanged, this, [this]() {
            m_viewRemoved.clear();
            emit attachmentsChanged();
        });
        connect(workspace, &sdk::Workspace::reviewCompleted, this, &Chat::reviewCompleted);
    }
    // After the tab is made: its state changes are seen.
    QMetaObject::invokeMethod(this, &Chat::connectionChanged, Qt::QueuedConnection);
}

Chat::~Chat()
{
    if (m_connection == nullptr) {
        return;
    }
    if (!m_sessionId.isEmpty()) {
        m_connection->detach(m_sessionId);
    }
    for (const auto &[id, transcript] : m_subagents) {
        m_connection->detach(id);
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

QString Chat::openingMethod() const
{
    if (m_loadId.isEmpty()) {
        return u"session/new"_s;
    }
    // Loaded, its history shown; resumed (no history) only by an agent that does not load.
    if (m_connection->canLoad()) {
        return u"session/load"_s;
    }
    return m_connection->canResume() ? u"session/resume"_s : u"session/new"_s;
}

void Chat::openSession()
{
    if (rpc() == nullptr) {
        return;
    }
    m_opening = true;
    m_connection->opening(this, true);
    const QList<McpServer> mcpServers{
        mcpServersFromJson(QSettings{}.value(QString::fromLatin1(mcpServersKey)).toString())
    };
    McpTokens::refresh(mcpServers, this, [this, mcpServers](const QStringList &failed) {
        if (!failed.isEmpty()) {
            m_transcript.addNotice(tr("The sign-in to %1 has ended: sign in again in Settings > Plugins > Agents > "
                                      "MCP Servers.")
                                       .arg(failed.join(u", "_s)));
        }
        requestSession(mcpServers);
    });
}

void Chat::openingEnded()
{
    m_opening = false;
    if (m_connection != nullptr) {
        m_connection->opening(this, false);
    }
}

void Chat::requestSession(const QList<McpServer> &mcpServers)
{
    sdk::JsonRpc *const connection{rpc()};
    if (connection == nullptr) {
        openingEnded();
        return;
    }
    const QString method{openingMethod()};
    const bool past{method != u"session/new"_s};
    const SessionServers servers{sessionServers(
        mcpServers,
        agentName(),
        m_connection->takesHttpMcp(),
        m_connection->takesSseMcp(),
        [](const QString &key) { return sdk::Secrets::read(u"agents"_s, key).value_or(QString{}); }
    )};
    if (!servers.leftOut.isEmpty()) {
        m_transcript.addNotice(tr("%1 does not take MCP servers over http or sse: %2 left out.")
                                   .arg(agentName(), servers.leftOut.join(u", "_s)));
    }
    QJsonObject params{{u"cwd"_s, cwd()}, {u"mcpServers"_s, servers.servers}};
    if (const QString instructions{m_connection->agent().instructions};
        m_connection->takesSystemPrompt() && !instructions.isEmpty()) {
        params.insert(u"systemPrompt"_s, systemPrompt(instructions));
    }
    if (past) {
        m_transcript.setSessionId(m_loadId);
        params.insert(u"sessionId"_s, m_loadId);
        // A loaded session's history comes as updates before the answer.
        m_connection->attach(m_loadId, this);
    }
    connection
        ->request(method, params, this, [this, method, past](std::expected<QJsonValue, sdk::JsonRpc::Error> answer) {
            openingEnded();
            if (!answer && past && m_connection != nullptr) {
                m_connection->detach(m_loadId);
            }
            if (!answer) {
                const bool signIn{answer.error().code == kAuthRequired && !authMethods().isEmpty()};
                setState(signIn ? u"authenticate"_s : u"failed"_s, answer.error().message);
                return;
            }
            m_sessionId = past ? m_loadId : answer->toObject().value(u"sessionId"_s).toString();
            m_transcript.setSessionId(m_sessionId);
            if (m_connection != nullptr) {
                m_connection->attach(m_sessionId, this);
            }
            sessionOpened(answer->toObject());
            if (method == u"session/resume"_s) {
                m_transcript.addNotice(tr("Resumed: %1 does not send the earlier messages.").arg(agentName()));
            } else if (!past && !m_loadId.isEmpty()) {
                m_transcript.addNotice(tr("%1 cannot load a past session: this is a new one.").arg(agentName()));
            }
            setState(u"ready"_s);
        });
}

void Chat::authenticate(const QString &methodId)
{
    if (m_state != u"authenticate"_s || rpc() == nullptr) {
        return;
    }
    if (m_connection->isTerminalMethod(methodId)) {
        const std::expected<void, QString> opened{m_connection->signInInTerminal(methodId)};
        setState(opened ? u"signingIn"_s : u"authenticate"_s, opened ? QString{} : opened.error());
        return;
    }
    setState(u"starting"_s);
    m_connection->authenticate(methodId, this, [this](const std::expected<void, QString> &done) {
        if (!done) {
            setState(u"authenticate"_s, done.error());
            return;
        }
        openSession();
    });
}

void Chat::continueSignIn()
{
    if (m_state != u"signingIn"_s) {
        return;
    }
    setState(u"starting"_s);
    m_connection->refreshAuthStatus();
    openSession();
}

void Chat::cancelSignIn()
{
    if (m_state == u"signingIn"_s) {
        setState(u"authenticate"_s);
    }
}

void Chat::send(const QString &text)
{
    if (m_state == u"busy"_s && !text.trimmed().isEmpty()) {
        m_queued.append(text);
        emit queuedChanged();
        return;
    }
    if (m_state != u"ready"_s || rpc() == nullptr || text.trimmed().isEmpty() || m_preparing > 0) {
        return;
    }
    QVariantList images;
    for (const QList<Attachment> &group : grouped(m_attachments)) {
        if (const QVariantMap stack{stackOf(group)}; stack.value(u"count"_s).toInt() > 0) {
            images.append(stack);
        }
    }
    m_transcript.addUser(text, attachments(), images);
    m_attachmentError.clear();
    if (m_title.isEmpty()) {
        constexpr qsizetype titleLength{80};
        setTitle(text.section(u'\n', 0, 0).left(titleLength));
    }
    setState(u"busy"_s);
    m_turn.start();
    m_writing.reset();
    const auto documentText{[](const QUrl &url) {
        const sdk::Workspace *const workspace{sdk::Workspace::shared()};
        const sdk::DocumentRef *const document{workspace == nullptr ? nullptr : workspace->document(url)};
        return document == nullptr ? QString{} : document->text();
    }};
    const QJsonObject params{
        {u"sessionId"_s, m_sessionId},
        {u"prompt"_s, promptBlocks(text, allAttachments(), m_connection->embedsContext(), documentText)},
    };
    m_attachments.clear();
    emit attachmentsChanged();
    rpc()->request(u"session/prompt"_s, params, this, [this](std::expected<QJsonValue, sdk::JsonRpc::Error> answer) {
        promptAnswered(answer);
    });
}

void Chat::promptAnswered(const std::expected<QJsonValue, sdk::JsonRpc::Error> &answer)
{
    const QString reason{answer ? answer->toObject().value(u"stopReason"_s).toString() : QString{}};
    if (!answer) {
        m_transcript.addNotice(answer.error().message);
    } else if (reason == u"cancelled"_s) {
        m_transcript.addNotice(tr("Stopped."));
    } else if (reason == u"refusal"_s) {
        m_transcript.addNotice(tr("The agent refused."));
    } else if (reason == u"max_tokens"_s || reason == u"max_turn_requests"_s) {
        m_transcript.addNotice(tr("The agent stopped: it reached its limit."));
    }
    turnEnded(answer ? answer->toObject() : QJsonObject{});
    remember();
    setState(u"ready"_s);
    if (reason == u"cancelled"_s) {
        return;
    }
    if (answer && !m_queued.isEmpty()) {
        sendQueued(0);
        return;
    }
    tell(tr("%1 finished").arg(agentName()), m_title);
}

std::optional<Attachment> Chat::inView() const
{
    const sdk::Workspace *const workspace{sdk::Workspace::shared()};
    const sdk::DocumentRef *const document{workspace == nullptr ? nullptr : workspace->activeDocument()};
    if (document == nullptr || document->url().isEmpty() || document->url() == m_viewRemoved ||
        std::ranges::any_of(m_attachments, [document](const Attachment &attachment) {
            return attachment.kind == Attachment::Kind::Document && attachment.url == document->url();
        })) {
        return std::nullopt;
    }
    return Attachment{.url = document->url(), .name = document->name(), .kind = Attachment::Kind::InView};
}

QList<Attachment> Chat::allAttachments() const
{
    QList<Attachment> all;
    if (std::optional<Attachment> view{inView()}) {
        all.append(*std::move(view));
    }
    all += m_attachments;
    return all;
}

QList<Attachment> Chat::chips() const
{
    QList<Attachment> chips;
    for (const QList<Attachment> &group : grouped(allAttachments())) {
        Attachment chip{group.constFirst()};
        if (!chip.video.isEmpty()) {
            const auto frames{std::ranges::count(group, Attachment::Kind::Image, &Attachment::kind)};
            chip.name =
                frames > 0 ? tr("%1, %n frames", nullptr, static_cast<qint32>(frames)).arg(chip.video) : chip.video;
            chip.kind = frames > 0 ? Attachment::Kind::Image : Attachment::Kind::Video;
        }
        chips.append(std::move(chip));
    }
    return chips;
}

QStringList Chat::attachments() const
{
    QStringList labels;
    std::ranges::transform(chips(), std::back_inserter(labels), attachmentLabel);
    return labels;
}

QStringList Chat::attachmentIcons() const
{
    QStringList icons;
    std::ranges::transform(chips(), std::back_inserter(icons), [](const Attachment &attachment) {
        switch (attachment.kind) {
        case Attachment::Kind::InView:
            return u"eye"_s;
        case Attachment::Kind::Problems:
            return u"exclamationmark.triangle"_s;
        case Attachment::Kind::Image:
            return u"photo"_s;
        case Attachment::Kind::Audio:
            return u"waveform"_s;
        case Attachment::Kind::Video:
            return u"film"_s;
        case Attachment::Kind::Document:
        case Attachment::Kind::Selection:
            break;
        }
        return u"doc.text"_s;
    });
    return icons;
}

QVariantList Chat::attachmentStacks() const
{
    QVariantList stacks;
    std::ranges::transform(grouped(allAttachments()), std::back_inserter(stacks), stackOf);
    return stacks;
}

bool Chat::takesImages() const
{
    return m_connection != nullptr && m_connection->takesImages();
}

bool Chat::takesAudio() const
{
    return m_connection != nullptr && m_connection->takesAudio();
}

void Chat::prepare(std::function<std::expected<QList<Attachment>, QString>()> read)
{
    ++m_preparing;
    m_attachmentError.clear();
    emit attachmentsChanged();
    QThreadPool::globalInstance()->start([chat = QPointer<Chat>{this}, read = std::move(read)] {
        std::expected<QList<Attachment>, QString> attachments{read()};
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [chat, attachments = std::move(attachments)] {
                if (chat.isNull()) {
                    return;
                }
                --chat->m_preparing;
                if (attachments) {
                    chat->m_attachments.append(*attachments);
                } else {
                    chat->m_attachmentError = attachments.error();
                }
                chat->copyToHost();
                emit chat->attachmentsChanged();
            },
            Qt::QueuedConnection
        );
    });
}

void Chat::attachFiles(const QList<QUrl> &urls)
{
    const bool images{takesImages()};
    const bool audio{takesAudio()};
    for (const QUrl &url : urls) {
        if (url.isLocalFile() && isVideoFile(url.toLocalFile())) {
            // On a host, the agent opens a copy of it there.
            prepare([path = url.toLocalFile(), frames = images ? videoFramesSetting() : 0, copied = remote()] {
                return std::expected<QList<Attachment>, QString>{videoAttachments(path, frames, copied)};
            });
        } else if (url.isLocalFile() && isMediaFile(url.toLocalFile())) {
            prepare([path = url.toLocalFile(), images, audio] {
                return mediaAttachment(path, images, audio).transform(&Chat::one);
            });
        } else {
            addAttachment(Attachment{.url = url, .name = url.fileName()});
        }
    }
}

bool Chat::pasteMedia()
{
    const QMimeData *const clipboard{QGuiApplication::clipboard()->mimeData()};
    if (clipboard == nullptr) {
        return false;
    }
    // Files copied in the Finder (which also gives their icon as an image).
    if (clipboard->hasUrls()) {
        QList<QUrl> media;
        std::ranges::copy_if(clipboard->urls(), std::back_inserter(media), [](const QUrl &url) {
            return url.isLocalFile() && isMediaFile(url.toLocalFile());
        });
        if (media.isEmpty()) {
            return false;
        }
        attachFiles(media);
        return true;
    }
    if (!clipboard->hasImage()) {
        return false;
    }
    if (!takesImages()) {
        m_attachmentError = tr("%1 does not take images.").arg(agentName());
        emit attachmentsChanged();
        return true;
    }
    prepare([image = qvariant_cast<QImage>(clipboard->imageData())] {
        return imageAttachment(image, tr("Pasted image")).transform(&Chat::one);
    });
    return true;
}

void Chat::attach(const QString &kind)
{
    const sdk::Workspace *const workspace{sdk::Workspace::shared()};
    const sdk::DocumentRef *const document{workspace == nullptr ? nullptr : workspace->activeDocument()};
    if (document == nullptr) {
        return;
    }
    std::optional<Attachment> attachment;
    if (kind == u"selection"_s) {
        attachment = selectionOf(workspace->activeView());
    } else if (kind == u"problems"_s) {
        const QString lines{problemLines(document->problems())};
        if (!lines.isEmpty()) {
            attachment = Attachment{
                .url = document->url(),
                .name = document->name(),
                .text = lines,
                .kind = Attachment::Kind::Problems,
            };
        }
    } else if (document->url().isLocalFile() && isMediaFile(document->url().toLocalFile()) && takesImages()) {
        // An image (or audio) in view: its bytes, not a link the agent may not open.
        attachFiles({document->url()});
        return;
    } else {
        attachment = Attachment{.url = document->url(), .name = document->name()};
    }
    if (attachment) {
        addAttachment(*std::move(attachment));
    }
}

void Chat::addAttachment(Attachment attachment)
{
    // Attached again: the newer replaces it.
    m_attachments.removeIf([&attachment](const Attachment &other) {
        return other.kind == attachment.kind && other.url == attachment.url;
    });
    m_attachments.append(std::move(attachment));
    emit attachmentsChanged();
}

std::optional<Attachment> Chat::activeSelection()
{
    const sdk::Workspace *const workspace{sdk::Workspace::shared()};
    return workspace == nullptr ? std::nullopt : selectionOf(workspace->activeView());
}

void Chat::findMentions(const QString &query)
{
    if (query.isEmpty()) {
        m_mentions.clear();
        emit mentionsChanged();
        return;
    }
    const QString root{m_folder.path() + u'/'};
    sdk::Files::find(m_folder, query, kMentions, this, [this, root](const QList<QUrl> &files) {
        m_mentions.clear();
        for (const QUrl &file : files) {
            const QString path{file.path()};
            m_mentions.append(QVariantMap{
                {u"url"_s, file},
                {u"name"_s, file.fileName()},
                {u"path"_s, path.startsWith(root) ? path.sliced(root.size()) : path},
            });
        }
        emit mentionsChanged();
    });
}

void Chat::mention(const QUrl &file)
{
    addAttachment(Attachment{.url = file, .name = file.fileName()});
    m_mentions.clear();
    emit mentionsChanged();
}

void Chat::removeAttachment(qint32 index)
{
    if (const std::optional<Attachment> view{inView()}; view) {
        if (index == 0) {
            m_viewRemoved = view->url;
            emit attachmentsChanged();
            return;
        }
        --index;
    }
    // By chip: a video's frames go together.
    qsizetype first{0};
    for (qint32 chip{0}; first < m_attachments.size(); ++chip) {
        qsizetype end{first + 1};
        while (end < m_attachments.size() && sameVideo(m_attachments.at(end - 1), m_attachments.at(end))) {
            ++end;
        }
        if (chip == index) {
            m_attachments.remove(first, end - first);
            emit attachmentsChanged();
            return;
        }
        first = end;
    }
}

bool Chat::remote() const
{
    return m_folder.scheme() == u"ssh"_s;
}

void Chat::copyToHost()
{
    if (!remote()) {
        return;
    }
    for (qsizetype i{m_attachments.size() - 1}; i >= 0; --i) {
        Attachment &link{m_attachments[i]};
        if (link.kind != Attachment::Kind::Video || !link.url.isLocalFile()) {
            continue;
        }
        if (link.data.isEmpty()) {
            m_attachmentError = tr("%1 is too large to copy to %2, where the agent runs: it is not sent.")
                                    .arg(link.name, m_folder.host());
            m_attachments.removeAt(i);
            continue;
        }
        QUrl copy{m_folder};
        copy.setPath(u"/tmp/kode-agents/%1/%2"_s.arg(link.group, link.name));
        const QByteArray bytes{std::exchange(link.data, {})};
        ++m_preparing;
        sdk::Files::write(
            copy,
            bytes,
            this,
            [this, group = link.group, copy](const std::expected<void, QString> &written) {
                --m_preparing;
                const auto found{std::ranges::find_if(m_attachments, [&group](const Attachment &attachment) {
                    return attachment.group == group && attachment.kind == Attachment::Kind::Video;
                })};
                if (found != m_attachments.end() && written) {
                    found->url = copy;
                } else if (found != m_attachments.end()) {
                    m_attachmentError = tr("%1 could not be copied to %2, where the agent runs: %3.")
                                            .arg(found->name, m_folder.host(), written.error());
                    m_attachments.erase(found);
                }
                emit attachmentsChanged();
            }
        );
    }
}

void Chat::cancel()
{
    sdk::JsonRpc *const connection{rpc()};
    if (m_state != u"busy"_s || connection == nullptr) {
        return;
    }
    connection->notify(u"session/cancel"_s, QJsonObject{{u"sessionId"_s, m_sessionId}});
    const QJsonObject cancelled{{u"outcome"_s, QJsonObject{{u"outcome"_s, u"cancelled"_s}}}};
    const Transcript::Cancelled left{m_transcript.cancelTurn()};
    for (const QVariant &id : left.permissions) {
        connection->respond(QJsonValue::fromVariant(id), cancelled);
    }
    for (const QVariant &id : left.edits) {
        refuse(id, tr("The turn was stopped."));
    }
    for (const QVariant &id : left.elicitations) {
        connection->respond(QJsonValue::fromVariant(id), QJsonObject{{u"action"_s, u"cancel"_s}});
    }
    // The subagents' tool calls still running.
    for (const auto &[id, transcript] : m_subagents) {
        std::ignore = transcript->cancelTurn();
    }
}

void Chat::rename(const QString &title)
{
    const QString named{title.trimmed()};
    if (named.isEmpty() || named == m_title) {
        return;
    }
    sdk::JsonRpc *const connection{rpc()};
    if (connection == nullptr || m_sessionId.isEmpty() || !m_connection->canSetTitle()) {
        m_named = true;
        setTitle(named);
        return;
    }
    connection->request(
        u"session/set_title"_s,
        QJsonObject{{u"sessionId"_s, m_sessionId}, {u"title"_s, named}},
        this,
        [this, named](std::expected<QJsonValue, sdk::JsonRpc::Error> answer) {
            if (!answer) {
                m_transcript.addNotice(answer.error().message);
                return;
            }
            m_named = true;
            // As the agent stored it.
            setTitle(answer->toObject().value(u"title"_s).toString(named));
        }
    );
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

void Chat::elicitationRequested(const QVariant &id, const QJsonObject &request)
{
    const QString mode{request.value(u"mode"_s).toString()};
    if (mode != u"form"_s && mode != u"url"_s) {
        respond(id, QJsonObject{{u"action"_s, u"decline"_s}});
        return;
    }
    const QJsonObject schema{request.value(u"requestedSchema"_s).toObject()};
    m_transcript.addElicitation(
        id,
        request.value(u"message"_s).toString(),
        schema.value(u"title"_s).toString(),
        mode == u"form"_s ? formFields(schema) : QVariantList{},
        mode == u"url"_s ? request.value(u"url"_s).toString() : QString{},
        request.value(u"elicitationId"_s).toString()
    );
    tell(tr("%1 asks you").arg(agentName()), request.value(u"message"_s).toString());
}

void Chat::elicitationCompleted(const QString &elicitationId)
{
    m_transcript.completeElicitation(elicitationId);
}

void Chat::setElicitationValue(qint32 row, const QString &name, const QVariant &value)
{
    m_transcript.setElicitationValue(row, name, value);
}

void Chat::acceptElicitation(qint32 row)
{
    const std::optional<Transcript::Item> pending{m_transcript.pendingElicitation(row)};
    if (!pending) {
        return;
    }
    const std::expected<QJsonObject, QString> content{formContent(pending->entries, pending->values)};
    if (!content) {
        m_transcript.setElicitationError(row, content.error());
        return;
    }
    const QVariant id{m_transcript.answerElicitation(row, u"accepted"_s)};
    if (!pending->answerOption.isEmpty()) {
        // Qwen Code's questions: the permission allowed, the answers beside it.
        respond(
            id,
            QJsonObject{
                {u"outcome"_s, QJsonObject{{u"outcome"_s, u"selected"_s}, {u"optionId"_s, pending->answerOption}}},
                {u"answers"_s, questionAnswers(*content, pending->entries.size() / 2)},
            }
        );
        return;
    }
    respond(id, QJsonObject{{u"action"_s, u"accept"_s}, {u"content"_s, *content}});
}

void Chat::declineElicitation(qint32 row)
{
    endElicitation(row, u"declined"_s, u"decline"_s);
}

void Chat::cancelElicitation(qint32 row)
{
    endElicitation(row, u"cancelled"_s, u"cancel"_s);
}

void Chat::endElicitation(qint32 row, const QString &status, const QString &action)
{
    const std::optional<Transcript::Item> pending{m_transcript.pendingElicitation(row)};
    if (!pending) {
        return;
    }
    const QVariant id{m_transcript.answerElicitation(row, status)};
    // Qwen Code's questions: a permission, not answered (Qwen Code takes it as declined).
    respond(
        id,
        pending->answerOption.isEmpty() ? QJsonObject{{u"action"_s, action}}
                                        : QJsonObject{{u"outcome"_s, QJsonObject{{u"outcome"_s, u"cancelled"_s}}}}
    );
}

QString Chat::openElicitation(qint32 row)
{
    const std::optional<Transcript::Item> pending{m_transcript.pendingElicitation(row)};
    const QUrl url{pending ? QUrl{pending->detail, QUrl::StrictMode} : QUrl{}};
    if (!url.isValid() || (url.scheme() != u"https"_s && url.scheme() != u"http"_s)) {
        return {};
    }
    // Accepted: the user goes; the card waits for elicitation/complete.
    respond(m_transcript.answerElicitation(row, u"opened"_s), QJsonObject{{u"action"_s, u"accept"_s}});
    return url.toString();
}

void Chat::setOption(const QString &id, const QString &value)
{
    sdk::JsonRpc *const connection{rpc()};
    if (connection == nullptr || m_sessionId.isEmpty()) {
        // Said aloud: a mode chosen while the agent is not connected would otherwise be lost.
        m_transcript.addNotice(tr("The agent is not connected; the setting was not changed."));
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
    m_writing.add(m_turn.elapsed(), contentText(update.value(u"content"_s).toObject()).size());
}

void Chat::turnEnded(const QJsonObject &result)
{
    // The ACP's draft: the turn's tokens, when the agent tells them.
    const QJsonObject usage{result.value(u"usage"_s).toObject()};
    const bool told{usage.contains(u"outputTokens"_s)};
    const qint64 tokens{
        told ? usage.value(u"outputTokens"_s).toInteger() + usage.value(u"thoughtTokens"_s).toInteger()
             : estimatedTokens(m_writing.characters())
    };
    const qint32 turn{++m_turnCount};
    const bool undoable{!m_turnFiles.isEmpty()};
    m_transcript
        .addStats(turnStats(m_turn.elapsed(), tokens, !told, m_writing.rate()), QString::number(turn), undoable);
    if (undoable) {
        m_turns.emplace(turn, std::exchange(m_turnFiles, {}));
        snapshotTurn(turn);
    }
}

QString Chat::markdown() const
{
    return m_transcript.markdown(agentName());
}

void Chat::exportFailed(const QString &error)
{
    m_transcript.addNotice(tr("Not exported: %1").arg(error));
}

void Chat::editQueued(qint32 index, const QString &text)
{
    if (index < 0 || index >= m_queued.size()) {
        return;
    }
    if (text.trimmed().isEmpty()) {
        m_queued.removeAt(index);
    } else {
        m_queued[index] = text;
    }
    emit queuedChanged();
}

void Chat::sendQueued(qint32 index)
{
    if (index < 0 || index >= m_queued.size() || m_state != u"ready"_s || m_preparing > 0) {
        return;
    }
    const QString text{m_queued.takeAt(index)};
    emit queuedChanged();
    send(text);
}

void Chat::setWatched(bool watched)
{
    if (m_watched == watched) {
        return;
    }
    m_watched = watched;
    if (watched) {
        m_finished.setActive(false);
    }
    emit watchedChanged();
}

QString Chat::notificationTag() const
{
    return u"agents|"_s + m_folder.toString() + u'|' + m_sessionId;
}

void Chat::tell(const QString &title, const QString &body)
{
    if (m_watched) {
        return;
    }
    m_finished.setText(body.isEmpty() ? title : u"%1: %2"_s.arg(title, body));
    m_finished.setActive(true);
    if (sdk::Workspace *const workspace{sdk::Workspace::shared()}; workspace != nullptr) {
        workspace->notify(title, body, notificationTag());
    }
}

void Chat::sessionUpdate(const QString &sessionId, const QJsonObject &update)
{
    // A subagent announced: its updates come here too, into its own conversation.
    if (update.value(u"sessionUpdate"_s).toString() == u"subagent_update"_s) {
        const QString child{update.value(u"sessionId"_s).toString()};
        if (!child.isEmpty() && !m_subagents.contains(child)) {
            auto transcript{std::make_unique<Transcript>()};
            transcript->setSessionId(child);
            connect(transcript.get(), &Transcript::placeReached, this, &Chat::placeReached);
            QQmlEngine::setObjectOwnership(transcript.get(), QQmlEngine::CppOwnership);
            m_subagents.emplace(child, std::move(transcript));
            if (m_connection != nullptr) {
                m_connection->attach(child, this);
            }
        }
    }
    const bool main{sessionId.isEmpty() || sessionId == m_sessionId || sessionId == m_loadId};
    if (!main) {
        if (const auto found{m_subagents.find(sessionId)}; found != m_subagents.end()) {
            found->second->apply(update);
        }
        return;
    }
    if (applySessionUpdate(update)) {
        return;
    }
    countWriting(update);
    m_transcript.apply(update);
    recordToolEdit(update);
}

void Chat::openLocation(const QString &path, qint32 line) const
{
    if (sdk::Workspace *const workspace{sdk::Workspace::shared()}; workspace != nullptr) {
        workspace->open(fileUrl(m_folder, path), line);
    }
}

void Chat::placeReached(const QString &path, qint32 line) const
{
    const QUrl file{fileUrl(m_folder, path)};
    // The folder itself (OpenCode's listings): not a document, here nor on a host.
    if (file.adjusted(QUrl::StripTrailingSlash) == m_folder.adjusted(QUrl::StripTrailingSlash)) {
        return;
    }
    if (sdk::Workspace *const workspace{sdk::Workspace::shared()}; m_follow && workspace != nullptr) {
        workspace->preview(file, line);
    }
}

Transcript *Chat::subagent(const QString &sessionId)
{
    const auto found{m_subagents.find(sessionId)};
    return found == m_subagents.end() ? nullptr : found->second.get();
}

QString Chat::sessionName(const QString &sessionId) const
{
    const auto &items{m_transcript.items()};
    const auto found{std::ranges::find_if(items, [&sessionId](const Transcript::Item &item) {
        return item.kind == u"subagent"_s && item.id == sessionId;
    })};
    if (found != items.end() && !found->title.isEmpty()) {
        return found->title;
    }
    return found != items.end() ? tr("Subagent") : agentName();
}

bool Chat::requestCancelled(const QVariant &requestId)
{
    const QString kind{m_transcript.cancelRequest(requestId)};
    if (kind.isEmpty()) {
        return false;
    }
    if (kind == u"edit"_s) {
        const QJsonValue wanted{QJsonValue::fromVariant(requestId)};
        m_writes.removeIf([&wanted](const PendingWrite &pending) {
            return QJsonValue::fromVariant(pending.requestId) == wanted;
        });
    }
    if (sdk::JsonRpc *const connection{rpc()}; connection != nullptr) {
        connection->respondError(QJsonValue::fromVariant(requestId), kRequestCancelled, tr("Cancelled by the agent."));
    }
    return true;
}

void Chat::permissionRequested(const QVariant &id, const QJsonObject &request)
{
    const QJsonObject toolCall{request.value(u"toolCall"_s).toObject()};
    m_transcript.addPermission(id, toolCall, request.value(u"options"_s).toArray());
    tell(tr("%1 asks for permission").arg(agentName()), toolCall.value(u"title"_s).toString());
}

void Chat::clientRequest(const QVariant &id, const QString &method, const QJsonObject &params)
{
    if (method == u"fs/read_text_file"_s) {
        readFile(id, params);
    } else if (method == u"fs/write_text_file"_s) {
        writeFile(id, params);
    } else {
        terminalRequest(id, method, params);
    }
}

void Chat::readFile(const QVariant &id, const QJsonObject &params)
{
    const QUrl url{fileUrl(m_folder, params.value(u"path"_s).toString())};
    const qint64 line{params.value(u"line"_s).toInteger()};
    const qint64 limit{params.value(u"limit"_s).toInteger()};
    // An open document as edited, else the file.
    if (const sdk::DocumentRef *const document{openDocument(url)}; document != nullptr) {
        respond(id, QJsonObject{{u"content"_s, linesOf(document->text(), line, limit)}});
        return;
    }
    sdk::Files::read(url, this, [this, id, line, limit](std::expected<QByteArray, QString> bytes) {
        if (!bytes) {
            refuse(id, bytes.error());
            return;
        }
        respond(id, QJsonObject{{u"content"_s, linesOf(QString::fromUtf8(*bytes), line, limit)}});
    });
}

void Chat::writeFile(const QVariant &id, const QJsonObject &params)
{
    const QString path{params.value(u"path"_s).toString()};
    PendingWrite pending{
        .requestId = id,
        .url = fileUrl(m_folder, path),
        .before = {},
        .after = params.value(u"content"_s).toString(),
    };
    const auto review{[this, path](const PendingWrite &write) {
        const QString before{write.before};
        const QString after{write.after};
        sdk::Diff::lines(before, after, this, [this, path, write](const QList<sdk::LineChange> &changes) {
            const QList<LineRun> runs{runsOf(changes)};
            // Asked only when the session's mode would ask: yolo means no question.
            const bool asks{QSettings{}.value(reviewEditsKey, true).toBool() && !writesWithoutAsking(m_options)};
            m_transcript.addEdit(write.requestId, path, changeSummary(runs), asks);
            if (!asks) {
                this->write(write);
                return;
            }
            m_writes.append(write);
            tell(tr("%1 wants to change a file").arg(agentName()), path);
        });
    }};
    if (const sdk::DocumentRef *const document{openDocument(pending.url)}; document != nullptr) {
        pending.before = document->text();
        review(std::move(pending));
        return;
    }
    // A new file is written from nothing.
    sdk::Files::read(pending.url, this, [pending, review](std::expected<QByteArray, QString> bytes) mutable {
        pending.before = bytes ? QString::fromUtf8(*bytes) : QString{};
        pending.existed = bytes.has_value();
        review(std::move(pending));
    });
}

void Chat::reviewEdit(qint32 row) const
{
    const QVariant id{m_transcript.requestIdAt(row)};
    const auto found{std::ranges::find(m_writes, id, &PendingWrite::requestId)};
    sdk::Workspace *const workspace{sdk::Workspace::shared()};
    if (found == m_writes.end() || workspace == nullptr) {
        return;
    }
    workspace->review(found->url, found->before, found->after, {tr("Now"), agentName()});
}

void Chat::reviewChange(qint32 row)
{
    std::optional<Transcript::Change> change{m_transcript.changeAt(row)};
    if (!change) {
        return;
    }
    const QUrl url{fileUrl(m_folder, change->path)};
    const QStringList titles{tr("Before"), agentName()};
    const auto show{[url, titles](const Transcript::Change &told, const QString &file) {
        sdk::Workspace *const workspace{sdk::Workspace::shared()};
        if (workspace == nullptr) {
            return;
        }
        if (const std::optional<QString> after{applied(file, told.before, told.after)}) {
            workspace->compare(url, file, *after, titles);
        } else {
            workspace->compare(url, told.before, told.after, titles);
        }
    }};
    if (const sdk::DocumentRef *const document{openDocument(url)}; document != nullptr) {
        show(*change, document->text());
        return;
    }
    sdk::Files::read(url, this, [show, told = *std::move(change)](std::expected<QByteArray, QString> bytes) {
        show(told, bytes ? QString::fromUtf8(*bytes) : QString{});
    });
}

void Chat::acceptEdit(qint32 row)
{
    const QVariant id{m_transcript.answerEdit(row, true)};
    const auto found{std::ranges::find(m_writes, id, &PendingWrite::requestId)};
    if (!id.isValid() || found == m_writes.end()) {
        return;
    }
    const PendingWrite pending{std::move(*found)};
    m_writes.erase(found);
    write(pending);
}

void Chat::rejectEdit(qint32 row)
{
    const QVariant id{m_transcript.answerEdit(row, false)};
    if (!id.isValid()) {
        return;
    }
    m_writes.removeIf([&id](const PendingWrite &pending) { return pending.requestId == id; });
    refuse(id, tr("The user rejected the change."));
}

template <typename Done> void Chat::replaceText(const QUrl &url, const QString &text, const Done &done)
{
    sdk::DocumentRef *const document{openDocument(url)};
    if (document == nullptr) {
        sdk::Files::write(url, text.toUtf8(), this, done);
        return;
    }
    // Into the open document, as one undo step: only the lines that change.
    const QString now{document->text()};
    const qint64 version{document->version()};
    const QPointer<sdk::DocumentRef> target{document};
    // Nothing unsaved before: saved after, as the file the agent's own tools read.
    const bool save{!document->modified()};
    sdk::Diff::lines(now, text, this, [now, text, version, target, save, done](const QList<sdk::LineChange> &changes) {
        QList<sdk::Edit> edits;
        std::ranges::transform(
            editsFor(now, text, runsOf(changes)),
            std::back_inserter(edits),
            [](const TextEdit &edit) {
                return sdk::Edit{.position = edit.position, .count = edit.count, .text = edit.text};
            }
        );
        if (target == nullptr || !target->applyEdits(edits, version)) {
            done(std::unexpected{tr("The document changed meanwhile.")});
            return;
        }
        if (save && !target->save()) {
            done(std::unexpected{tr("The document could not be saved.")});
            return;
        }
        done({});
    });
}

void Chat::write(const PendingWrite &pending)
{
    if (const sdk::DocumentRef *const document{openDocument(pending.url)}; document != nullptr) {
        recordChange(pending.url, document->text(), true);
    } else {
        recordChange(pending.url, pending.before, pending.existed);
    }
    replaceText(pending.url, pending.after, [this, id = pending.requestId](std::expected<void, QString> done) {
        if (!done) {
            refuse(id, done.error());
            return;
        }
        respond(id, QJsonObject{});
    });
}

void Chat::reviewCompleted(const QUrl &file, const QString &text, const QList<sdk::LineChange> &rejected)
{
    const auto found{std::ranges::find(m_writes, file, &PendingWrite::url)};
    if (found == m_writes.end()) {
        return;
    }
    PendingWrite pending{std::move(*found)};
    m_writes.erase(found);
    if (rejected.isEmpty()) {
        m_transcript.answerEditOf(pending.requestId, u"accepted"_s);
        write(pending);
        return;
    }
    if (text == pending.before) {
        m_transcript.answerEditOf(pending.requestId, u"rejected"_s);
        refuse(pending.requestId, tr("The user rejected the change."));
        return;
    }
    m_transcript.answerEditOf(pending.requestId, u"partial"_s);
    // Written, but the agent's content was not: it is told what was left out, to read the file again.
    const QString told{
        u"The user accepted only part of the change: %1 were left out, the rest was written. Read the file "
        "again before changing it further."_s.arg(rejectedLines(runsOf(rejected)))
    };
    pending.after = text;
    if (const sdk::DocumentRef *const document{openDocument(pending.url)}; document != nullptr) {
        recordChange(pending.url, document->text(), true);
    } else {
        recordChange(pending.url, pending.before, pending.existed);
    }
    replaceText(pending.url, text, [this, id = pending.requestId, told](std::expected<void, QString> done) {
        refuse(id, done ? told : done.error());
    });
}

void Chat::recordChange(const QUrl &url, const QString &before, bool existed)
{
    if (m_state != u"busy"_s || std::ranges::contains(m_turnFiles, url, &TurnFile::url)) {
        return;
    }
    m_turnFiles.append(TurnFile{.url = url, .before = before, .after = std::nullopt, .existed = existed});
}

void Chat::recordToolEdit(const QJsonObject &update)
{
    const QString kind{update.value(u"sessionUpdate"_s).toString()};
    if (kind != u"tool_call"_s && kind != u"tool_call_update"_s) {
        return;
    }
    const QString id{update.value(u"toolCallId"_s).toString()};
    const auto &items{m_transcript.items()};
    const auto tool{std::ranges::find_if(items, [&id](const Transcript::Item &item) {
        return item.kind == u"tool"_s && item.id == id;
    })};
    if (tool == items.end() || tool->change.path.isEmpty() || tool->status == u"failed"_s ||
        tool->status == u"cancelled"_s) {
        return;
    }
    const Transcript::Change change{tool->change};
    const QUrl url{fileUrl(m_folder, change.path)};
    const bool made{tool->status == u"completed"_s};
    // Seen before it is made: the file as it is. Seen made: the file with the edit taken back,
    // unless the diff does not tell the old text (a whole file written).
    const auto record{[this, url, change, made](const std::optional<QString> &now) {
        if (!made) {
            recordChange(url, now.value_or(QString{}), now.has_value());
            return;
        }
        if (now && !change.before.isEmpty()) {
            if (const std::optional<QString> before{applied(*now, change.after, change.before)}) {
                recordChange(url, *before, true);
            }
        }
    }};
    if (const sdk::DocumentRef *const document{openDocument(url)}; document != nullptr) {
        record(document->text());
        return;
    }
    sdk::Files::read(url, this, [record](std::expected<QByteArray, QString> bytes) {
        record(bytes ? std::optional<QString>{QString::fromUtf8(*bytes)} : std::nullopt);
    });
}

void Chat::snapshotTurn(qint32 turn)
{
    const auto found{m_turns.find(turn)};
    if (found == m_turns.end()) {
        return;
    }
    for (TurnFile &file : found->second) {
        if (const sdk::DocumentRef *const document{openDocument(file.url)}; document != nullptr) {
            file.after = document->text();
            file.settled = true;
            continue;
        }
        sdk::Files::read(file.url, this, [this, turn, url = file.url](std::expected<QByteArray, QString> bytes) {
            const auto ended{m_turns.find(turn)};
            if (ended == m_turns.end()) {
                return;
            }
            const auto left{std::ranges::find(ended->second, url, &TurnFile::url)};
            if (left != ended->second.end()) {
                left->after = bytes ? std::optional<QString>{QString::fromUtf8(*bytes)} : std::nullopt;
                left->settled = true;
            }
            settleTurn(turn);
        });
    }
    settleTurn(turn);
}

void Chat::settleTurn(qint32 turn)
{
    const auto found{m_turns.find(turn)};
    if (found == m_turns.end() || !std::ranges::all_of(found->second, &TurnFile::settled)) {
        return;
    }
    // Files the turn left as they were (an edit refused): nothing to undo.
    found->second.removeIf([](const TurnFile &file) {
        return file.existed ? file.after == file.before : !file.after.has_value();
    });
    if (found->second.isEmpty()) {
        m_turns.erase(found);
        m_transcript.setTurnStatus(QString::number(turn), QString{});
    }
}

void Chat::undoTurn(qint32 row)
{
    const auto &items{m_transcript.items()};
    if (row < 0 || row >= items.size() || items.at(row).kind != u"stats"_s || items.at(row).status != u"undoable"_s) {
        return;
    }
    const QString id{items.at(row).id};
    const auto found{m_turns.find(id.toInt())};
    if (found == m_turns.end()) {
        return;
    }
    const qint32 turn{found->first};
    const QList<TurnFile> files{std::move(found->second)};
    m_turns.erase(found);
    m_transcript.setTurnStatus(id, u"undoing"_s);
    m_undoing[turn] = Undoing{.notRestored = {}, .waiting = files.size()};
    for (const TurnFile &file : files) {
        restoreFile(turn, file);
    }
}

void Chat::restoreFile(qint32 turn, const TurnFile &file)
{
    const auto restore{[this, turn, file](const std::optional<QString> &now) {
        const QString name{file.url.fileName()};
        // Changed since the turn left it (or gone): left alone.
        if (!file.settled || now != file.after) {
            fileRestored(turn, name, false);
            return;
        }
        const auto finish{[this, turn, name](std::expected<void, QString> done) {
            fileRestored(turn, name, done.has_value());
        }};
        if (!file.existed) {
            sdk::Files::trash(file.url, this, finish);
            return;
        }
        replaceText(file.url, file.before, finish);
    }};
    if (const sdk::DocumentRef *const document{openDocument(file.url)}; document != nullptr) {
        restore(document->text());
        return;
    }
    sdk::Files::read(file.url, this, [restore](std::expected<QByteArray, QString> bytes) {
        restore(bytes ? std::optional<QString>{QString::fromUtf8(*bytes)} : std::nullopt);
    });
}

void Chat::fileRestored(qint32 turn, const QString &name, bool restored)
{
    const auto found{m_undoing.find(turn)};
    if (found == m_undoing.end()) {
        return;
    }
    if (!restored) {
        found->second.notRestored.append(name);
    }
    if (--found->second.waiting > 0) {
        return;
    }
    const QStringList notRestored{std::move(found->second.notRestored)};
    m_undoing.erase(found);
    m_transcript.setTurnStatus(
        QString::number(turn),
        u"undone"_s,
        notRestored.isEmpty() ? QString{} : tr("Not restored, changed since: %1").arg(notRestored.join(u", "_s))
    );
}

void Chat::terminalRequest(const QVariant &id, const QString &method, const QJsonObject &params)
{
    if (method == u"terminal/create"_s) {
        createTerminal(id, params);
        return;
    }
    const QString terminalId{params.value(u"terminalId"_s).toString()};
    Terminal *const found{terminal(terminalId)};
    if (found == nullptr) {
        if (const sdk::JsonRpc *const connection{rpc()}; connection != nullptr) {
            rpc()->respondError(QJsonValue::fromVariant(id), kInvalidParams, tr("No terminal %1.").arg(terminalId));
        }
        return;
    }
    if (method == u"terminal/output"_s) {
        respond(id, found->outputAnswer());
    } else if (method == u"terminal/wait_for_exit"_s) {
        found->whenExited([this, id](const QJsonObject &status) { respond(id, status); });
    } else if (method == u"terminal/kill"_s) {
        found->kill();
        respond(id, QJsonObject{});
    } else if (method == u"terminal/release"_s) {
        std::erase_if(m_terminals, [found](const auto &terminal) { return terminal.get() == found; });
        respond(id, QJsonObject{});
    }
}

void Chat::createTerminal(const QVariant &id, const QJsonObject &params)
{
    const QString terminalId{u"term-%1"_s.arg(++m_terminalSerial)};
    auto terminal{std::make_unique<Terminal>(terminalId, params, m_folder)};
    const Terminal *const made{terminal.get()};
    connect(terminal.get(), &Terminal::outputChanged, this, [this, made]() {
        m_transcript.setTerminalOutput(made->id(), u"$ "_s + made->commandLine() + u"\n"_s + made->output());
    });
    m_terminals.emplace_back(std::move(terminal));
    respond(id, QJsonObject{{u"terminalId"_s, terminalId}});
}

Terminal *Chat::terminal(const QString &id) const
{
    const auto found{std::ranges::find_if(m_terminals, [&id](const auto &terminal) { return terminal->id() == id; })};
    return found == m_terminals.end() ? nullptr : found->get();
}

void Chat::respond(const QVariant &id, const QJsonValue &result) const
{
    if (sdk::JsonRpc *const connection{rpc()}; connection != nullptr) {
        connection->respond(QJsonValue::fromVariant(id), result);
    }
}

void Chat::refuse(const QVariant &id, const QString &message) const
{
    if (sdk::JsonRpc *const connection{rpc()}; connection != nullptr) {
        connection->respondError(QJsonValue::fromVariant(id), kRefused, message);
    }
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
    const bool signIn{state == u"authenticate"_s && m_state != u"authenticate"_s && m_state != u"signingIn"_s};
    m_state = state;
    m_error = error;
    emit stateChanged();
    if (signIn) {
        tell(tr("%1 needs you to sign in").arg(agentName()), {});
    }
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
    setSessionHidden(m_folder, m_sessionId, false);
    session.insert(u"id"_s, m_sessionId);
    session.insert(u"agent"_s, agentName());
    if (!m_title.isEmpty()) {
        session.insert(u"title"_s, m_title);
    }
    if (m_named) {
        session.insert(u"named"_s, true);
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
    return folderPath(m_folder);
}

} // namespace kode::plugins::agents
