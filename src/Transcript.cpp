#include "Transcript.h"

#include "Elicitation.h"

#include "ClientFiles.h"

#include <QJsonArray>

#include <algorithm>
#include <iterator>
#include <ranges>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

// A tool call's content (its `content` array) as text: each block's text, a
// diff's file, a terminal's mention.
QString toolContent(const QJsonArray &content)
{
    QStringList parts;
    for (const auto &value : content) {
        const QJsonObject item{value.toObject()};
        const QString type{item.value(u"type"_s).toString()};
        if (type == u"content"_s) {
            parts.append(contentText(item.value(u"content"_s).toObject()));
        } else if (type == u"diff"_s) {
            parts.append(item.value(u"path"_s).toString());
        }
    }
    parts.removeAll(QString{});
    return parts.join(u'\n');
}

Transcript::Change changeOf(const QJsonArray &content)
{
    const auto found{std::ranges::find_if(content, [](const auto &value) {
        return value.toObject().value(u"type"_s).toString() == u"diff"_s;
    })};
    if (found == content.end()) {
        return {};
    }
    const QJsonObject diff{(*found).toObject()};
    return {
        .path = diff.value(u"path"_s).toString(),
        .before = diff.value(u"oldText"_s).toString(),
        .after = diff.value(u"newText"_s).toString(),
    };
}

QString terminalOf(const QJsonArray &content)
{
    const auto found{std::ranges::find_if(content, [](const auto &value) {
        return value.toObject().value(u"type"_s).toString() == u"terminal"_s;
    })};
    return found == content.end() ? QString{} : (*found).toObject().value(u"terminalId"_s).toString();
}

// A terminal's last lines, for a tool call's detail.
QString tail(const QString &output)
{
    constexpr qsizetype shown{40};
    const QStringList lines{output.split(u'\n')};
    return lines.size() <= shown ? output : lines.mid(lines.size() - shown).join(u'\n');
}

QString firstLocation(const QJsonArray &locations)
{
    return locations.isEmpty() ? QString{} : locations.first().toObject().value(u"path"_s).toString();
}

Transcript::Item itemOf(const QString &kind)
{
    Transcript::Item item;
    item.kind = kind;
    return item;
}

bool settled(const QString &status)
{
    return status == u"completed"_s || status == u"failed"_s || status == u"cancelled"_s;
}

// `text` in a fence longer than any run of backticks in it.
QString fenced(const QString &text)
{
    qsizetype longest{0};
    qsizetype run{0};
    std::ranges::for_each(text, [&longest, &run](QChar character) {
        run = character == u'`' ? run + 1 : 0;
        longest = std::max(longest, run);
    });
    const QString fence(std::max<qsizetype>(3, longest + 1), u'`');
    return fence + u'\n' + text + (text.endsWith(u'\n') ? QString{} : u"\n"_s) + fence;
}

QString quoted(const QString &text)
{
    return u"> "_s + QString{text}.replace(u'\n', u"\n> "_s);
}

QString planMarkdown(const Transcript::Item &item)
{
    QStringList lines{u"**Plan**"_s};
    if (!item.text.isEmpty()) {
        lines.append(item.text);
    }
    std::ranges::transform(item.entries, std::back_inserter(lines), [](const QVariant &value) {
        const QVariantMap entry{value.toMap()};
        const bool done{entry.value(u"status"_s).toString() == u"completed"_s};
        return (done ? u"- [x] "_s : u"- [ ] "_s) + entry.value(u"content"_s).toString();
    });
    return lines.join(u'\n');
}

QString toolMarkdown(const Transcript::Item &item)
{
    const QString title{u"- **%1**"_s.arg(item.title.isEmpty() ? item.toolKind : item.title)};
    return item.detail.isEmpty() ? title : title + u"\n\n"_s + fenced(item.detail);
}

// An item but a prompt or a message, as Markdown; empty: left out.
QString otherMarkdown(const Transcript::Item &item)
{
    if (item.kind == u"thought"_s) {
        return quoted(item.text);
    }
    if (item.kind == u"tool"_s) {
        return toolMarkdown(item);
    }
    if (item.kind == u"plan"_s) {
        return planMarkdown(item);
    }
    if (item.kind == u"permission"_s || item.kind == u"edit"_s) {
        return u"*%1: %2*"_s.arg(item.title, item.kind == u"edit"_s ? item.status : item.text);
    }
    if (item.kind == u"elicitation"_s || item.kind == u"message"_s) {
        return quoted(item.text);
    }
    return item.text.isEmpty() ? QString{} : u"*%1*"_s.arg(item.text);
}

} // namespace

QString Transcript::markdown(const QString &agent) const
{
    QStringList parts;
    if (!m_title.isEmpty()) {
        parts.append(u"# "_s + m_title);
    }
    QString speaker;
    for (const Item &item : m_items) {
        const bool spoken{item.kind == u"user"_s || item.kind == u"agent"_s};
        if (spoken) {
            const QString who{item.kind == u"user"_s ? tr("You") : agent};
            if (who != speaker) {
                parts.append(u"## "_s + who);
                speaker = who;
            }
            parts.append(item.text);
            continue;
        }
        if (const QString text{otherMarkdown(item)}; !text.isEmpty()) {
            parts.append(text);
        }
    }
    return parts.join(u"\n\n"_s) + u'\n';
}

QString contentText(const QJsonObject &block)
{
    const QString type{block.value(u"type"_s).toString()};
    if (type == u"text"_s) {
        return block.value(u"text"_s).toString();
    }
    if (type == u"resource_link"_s) {
        return u"["_s + block.value(u"name"_s).toString() + u"]("_s + block.value(u"uri"_s).toString() + u")"_s;
    }
    if (type == u"resource"_s) {
        return block.value(u"resource"_s).toObject().value(u"uri"_s).toString();
    }
    if (type == u"image"_s) {
        return QObject::tr("(an image)");
    }
    return {};
}

Transcript::Transcript(QObject *parent) : QAbstractListModel{parent}
{
    connect(this, &Transcript::rowsInserted, this, &Transcript::refind);
    connect(this, &Transcript::rowsRemoved, this, &Transcript::refind);
    connect(this, &Transcript::modelReset, this, &Transcript::refind);
    connect(this, &Transcript::dataChanged, this, &Transcript::refind);
}

qint32 Transcript::foundRow() const
{
    return m_foundCurrent >= 0 && m_foundCurrent < m_found.size() ? m_found.at(m_foundCurrent) : -1;
}

void Transcript::find(const QString &text, bool caseSensitive, bool regularExpression)
{
    m_find = QRegularExpression{
        regularExpression ? text : QRegularExpression::escape(text),
        caseSensitive ? QRegularExpression::NoPatternOption : QRegularExpression::CaseInsensitiveOption
    };
    m_findError = m_find.isValid() ? QString{} : m_find.errorString();
    m_foundCurrent = -1;
    refind();
    if (!m_found.isEmpty()) {
        m_foundCurrent = static_cast<qint32>(m_found.size() - 1);
    }
    emit foundChanged();
}

void Transcript::findNext()
{
    if (!m_found.isEmpty()) {
        m_foundCurrent = (m_foundCurrent + 1) % static_cast<qint32>(m_found.size());
        emit foundChanged();
    }
}

void Transcript::findPrevious()
{
    if (!m_found.isEmpty()) {
        const auto count{static_cast<qint32>(m_found.size())};
        m_foundCurrent = (m_foundCurrent - 1 + count) % count;
        emit foundChanged();
    }
}

bool Transcript::holds(const Item &item) const
{
    const auto matches{[this](const QString &text) { return text.contains(m_find); }};
    return matches(item.text) || matches(item.title) || matches(item.detail) ||
           std::ranges::any_of(item.entries, [&matches](const QVariant &entry) {
               return matches(entry.toMap().value(u"content"_s).toString());
           });
}

void Transcript::refind()
{
    if (m_found.isEmpty() && (m_find.pattern().isEmpty() || !m_find.isValid())) {
        return;
    }
    const qint32 row{foundRow()};
    QList<qint32> found;
    if (!m_find.pattern().isEmpty() && m_find.isValid()) {
        std::ranges::copy_if(
            std::views::iota(qint32{0}, static_cast<qint32>(m_items.size())),
            std::back_inserter(found),
            [this](qint32 index) { return holds(m_items.at(index)); }
        );
    }
    if (found == m_found) {
        return;
    }
    m_found = std::move(found);
    // The row shown stays shown while it holds the text.
    m_foundCurrent = static_cast<qint32>(m_found.indexOf(row));
    emit foundChanged();
}

int Transcript::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_items.size());
}

QVariant Transcript::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_items.size()) {
        return {};
    }
    const Item &item{m_items.at(index.row())};
    switch (role) {
    case KindRole:
        return item.kind;
    case TextRole:
        return item.text;
    case TitleRole:
        return item.title;
    case StatusRole:
        return item.status;
    case ToolKindRole:
        return item.toolKind;
    case DetailRole:
        return item.detail;
    case EntriesRole:
        return item.entries;
    case ReviewableRole:
        return !item.change.path.isEmpty();
    case ValuesRole:
        return item.values;
    case ErrorRole:
        return item.error;
    case SessionRole:
        return item.session;
    case LocationsRole:
        return item.locations;
    default:
        return {};
    }
}

QHash<int, QByteArray> Transcript::roleNames() const
{
    static const QHash<int, QByteArray> names{
        {KindRole, "kind"},
        {TextRole, "text"},
        {TitleRole, "title"},
        {StatusRole, "status"},
        {ToolKindRole, "toolKind"},
        {DetailRole, "detail"},
        {EntriesRole, "entries"},
        {ReviewableRole, "reviewable"},
        {ValuesRole, "values"},
        {ErrorRole, "error"},
        {SessionRole, "session"},
        {LocationsRole, "locations"},
    };
    return names;
}

void Transcript::apply(const QJsonObject &update)
{
    const QString kind{update.value(u"sessionUpdate"_s).toString()};
    if (kind == u"agent_message_chunk"_s) {
        appendChunk(u"agent"_s, update);
    } else if (kind == u"user_message_chunk"_s) {
        appendChunk(u"user"_s, update);
    } else if (kind == u"agent_thought_chunk"_s) {
        appendChunk(u"thought"_s, update);
    } else if (kind == u"tool_call"_s || kind == u"tool_call_update"_s) {
        updateTool(update, kind == u"tool_call"_s);
    } else if (kind == u"plan"_s) {
        setPlan(update.value(u"entries"_s).toArray());
    } else if (kind == u"plan_update"_s) {
        updatePlan(update.value(u"plan"_s).toObject());
    } else if (kind == u"plan_removed"_s) {
        removePlan(update.value(u"planId"_s).toString());
    } else if (kind == u"notice"_s) {
        addAgentNotice(update);
    } else if (kind == u"compaction_update"_s || kind == u"compaction_summary_chunk"_s) {
        updateCompaction(update, kind == u"compaction_summary_chunk"_s);
    } else if (kind == u"subagent_update"_s) {
        updateSubagent(update);
    } else if (kind == u"session_message"_s || kind == u"session_message_chunk"_s) {
        updateMessage(update, kind == u"session_message_chunk"_s);
    } else if (kind == u"session_info_update"_s && update.value(u"title"_s).isString()) {
        m_title = update.value(u"title"_s).toString();
        emit titleChanged();
    }
}

void Transcript::addUser(const QString &text, const QStringList &attached, const QStringList &images)
{
    Item user{itemOf(u"user"_s)};
    user.text = text;
    user.detail = attached.join(u" · "_s);
    std::ranges::copy(images, std::back_inserter(user.entries));
    append(std::move(user));
}

void Transcript::addNotice(const QString &text)
{
    Item notice{itemOf(u"notice"_s)};
    notice.text = text;
    append(std::move(notice));
}

void Transcript::addStats(const QString &text, const QString &turn, bool undoable)
{
    Item stats{itemOf(u"stats"_s)};
    stats.text = text;
    stats.id = turn;
    stats.status = undoable ? u"undoable"_s : QString{};
    append(std::move(stats));
}

void Transcript::setTurnStatus(const QString &turn, const QString &status, const QString &detail)
{
    const qsizetype row{rowOf(u"stats"_s, turn)};
    if (row < 0) {
        return;
    }
    m_items[row].status = status;
    m_items[row].detail = detail;
    changed(row);
}

bool Transcript::asksQuestions(const QJsonObject &toolCall)
{
    const QJsonObject meta{toolCall.value(u"_meta"_s).toObject()};
    return meta.value(u"qwenInteractionKind"_s).toString() == u"user_question"_s &&
           !meta.value(u"qwenQuestions"_s).toArray().isEmpty();
}

void Transcript::addPermission(const QVariant &requestId, const QJsonObject &toolCall, const QJsonArray &options)
{
    if (asksQuestions(toolCall)) {
        const auto allow{std::ranges::find_if(options, [](const QJsonValue &option) {
            return option.toObject().value(u"kind"_s).toString().startsWith(u"allow"_s);
        })};
        const QJsonValue chosen{allow != options.end() ? *allow : options.isEmpty() ? QJsonValue{} : options.first()};
        Item questions{itemOf(u"elicitation"_s)};
        questions.requestId = requestId;
        questions.text = toolCall.value(u"title"_s).toString();
        questions.entries = questionFields(toolCall.value(u"_meta"_s)[u"qwenQuestions"_s].toArray());
        questions.status = u"pending"_s;
        questions.answerOption = chosen.toObject().value(u"optionId"_s).toString();
        append(std::move(questions));
        return;
    }
    QVariantList entries;
    for (const auto &value : options) {
        const QJsonObject option{value.toObject()};
        entries.append(QVariantMap{
            {u"optionId"_s, option.value(u"optionId"_s).toString()},
            {u"name"_s, option.value(u"name"_s).toString()},
            {u"kind"_s, option.value(u"kind"_s).toString()},
        });
    }
    Item permission{itemOf(u"permission"_s)};
    permission.requestId = requestId;
    permission.id = toolCall.value(u"toolCallId"_s).toString();
    permission.title = toolCall.value(u"title"_s).toString();
    permission.status = u"pending"_s;
    permission.entries = std::move(entries);
    permission.change = changeOf(toolCall.value(u"content"_s).toArray());
    if (permission.change.path.isEmpty()) {
        // Its tool call told it already.
        const auto tool{std::ranges::find_if(m_items, [&permission](const Item &item) {
            return item.kind == u"tool"_s && item.id == permission.id;
        })};
        if (tool != m_items.end()) {
            permission.change = tool->change;
        }
    }
    if (!permission.change.path.isEmpty()) {
        permission.detail = quickSummary(permission.change.before, permission.change.after);
    }
    append(std::move(permission));
}

std::optional<Transcript::Change> Transcript::changeAt(qint32 row) const
{
    if (row < 0 || row >= m_items.size() || m_items.at(row).change.path.isEmpty()) {
        return std::nullopt;
    }
    return m_items.at(row).change;
}

QVariant Transcript::answerPermission(qint32 row, const QString &name)
{
    if (row < 0 || row >= m_items.size() || m_items.at(row).kind != u"permission"_s ||
        m_items.at(row).status != u"pending"_s) {
        return {};
    }
    m_items[row].status = u"answered"_s;
    m_items[row].text = name;
    changed(row);
    return m_items.at(row).requestId;
}

void Transcript::addEdit(const QVariant &requestId, const QString &path, const QString &summary, bool review)
{
    Item edit{itemOf(u"edit"_s)};
    edit.requestId = requestId;
    edit.title = path;
    edit.detail = summary;
    edit.status = review ? u"pending"_s : u"accepted"_s;
    append(std::move(edit));
}

QVariant Transcript::answerEdit(qint32 row, bool accepted)
{
    if (row < 0 || row >= m_items.size() || m_items.at(row).kind != u"edit"_s ||
        m_items.at(row).status != u"pending"_s) {
        return {};
    }
    m_items[row].status = accepted ? u"accepted"_s : u"rejected"_s;
    changed(row);
    return m_items.at(row).requestId;
}

bool Transcript::answerEditOf(const QVariant &requestId, const QString &status)
{
    const QJsonValue wanted{QJsonValue::fromVariant(requestId)};
    const auto found{std::ranges::find_if(m_items, [&wanted](const Item &item) {
        return item.kind == u"edit"_s && item.status == u"pending"_s &&
               QJsonValue::fromVariant(item.requestId) == wanted;
    })};
    if (found == m_items.end()) {
        return false;
    }
    found->status = status;
    changed(found - m_items.begin());
    return true;
}

QVariant Transcript::requestIdAt(qint32 row) const
{
    return row < 0 || row >= m_items.size() ? QVariant{} : m_items.at(row).requestId;
}

void Transcript::addElicitation(
    const QVariant &requestId,
    const QString &message,
    const QString &title,
    const QVariantList &fields,
    const QString &url,
    const QString &elicitationId
)
{
    Item elicitation{itemOf(u"elicitation"_s)};
    elicitation.requestId = requestId;
    elicitation.text = message;
    elicitation.title = title;
    elicitation.entries = fields;
    elicitation.values = defaultValues(fields);
    elicitation.detail = url;
    elicitation.id = elicitationId;
    elicitation.status = u"pending"_s;
    append(std::move(elicitation));
}

std::optional<Transcript::Item> Transcript::pendingElicitation(qint32 row) const
{
    if (row < 0 || row >= m_items.size() || m_items.at(row).kind != u"elicitation"_s ||
        m_items.at(row).status != u"pending"_s) {
        return std::nullopt;
    }
    return m_items.at(row);
}

void Transcript::setElicitationValue(qint32 row, const QString &name, const QVariant &value)
{
    if (!pendingElicitation(row)) {
        return;
    }
    // No change signal: the card holds what was typed already.
    m_items[row].values.insert(name, value);
}

void Transcript::setElicitationError(qint32 row, const QString &error)
{
    if (!pendingElicitation(row) || m_items.at(row).error == error) {
        return;
    }
    m_items[row].error = error;
    changed(row);
}

QVariant Transcript::answerElicitation(qint32 row, const QString &status)
{
    if (!pendingElicitation(row)) {
        return {};
    }
    m_items[row].status = status;
    m_items[row].error.clear();
    changed(row);
    return m_items.at(row).requestId;
}

void Transcript::completeElicitation(const QString &elicitationId)
{
    for (qsizetype row{0}; row < m_items.size(); ++row) {
        Item &item{m_items[row]};
        if (item.kind == u"elicitation"_s && item.id == elicitationId &&
            (item.status == u"opened"_s || item.status == u"pending"_s)) {
            item.status = u"completed"_s;
            changed(row);
        }
    }
}

void Transcript::setTerminalOutput(const QString &id, const QString &output)
{
    for (qsizetype row{0}; row < m_items.size(); ++row) {
        if (m_items.at(row).kind == u"tool"_s && m_items.at(row).terminal == id) {
            m_items[row].detail = tail(output);
            changed(row);
        }
    }
}

Transcript::Cancelled Transcript::cancelTurn()
{
    Cancelled cancelled;
    for (qsizetype row{0}; row < m_items.size(); ++row) {
        Item &item{m_items[row]};
        const bool running{item.kind == u"tool"_s && !settled(item.status)};
        const bool asking{item.kind == u"permission"_s && item.status == u"pending"_s};
        const bool reviewing{item.kind == u"edit"_s && item.status == u"pending"_s};
        const bool eliciting{item.kind == u"elicitation"_s && item.status == u"pending"_s};
        if (!running && !asking && !reviewing && !eliciting) {
            continue;
        }
        if (eliciting) {
            (item.answerOption.isEmpty() ? cancelled.elicitations : cancelled.permissions).append(item.requestId);
        }
        if (asking) {
            cancelled.permissions.append(item.requestId);
        }
        if (reviewing) {
            cancelled.edits.append(item.requestId);
        }
        item.status = u"cancelled"_s;
        changed(row);
    }
    return cancelled;
}

void Transcript::clear()
{
    beginResetModel();
    m_items.clear();
    endResetModel();
    if (!m_title.isEmpty()) {
        m_title.clear();
        emit titleChanged();
    }
}

void Transcript::appendChunk(const QString &kind, const QJsonObject &update)
{
    const QString text{contentText(update.value(u"content"_s).toObject())};
    const QString messageId{update.value(u"messageId"_s).toString()};
    if (!m_items.isEmpty() && m_items.constLast().kind == kind &&
        (messageId.isEmpty() || m_items.constLast().id == messageId)) {
        m_items.last().text += text;
        changed(m_items.size() - 1);
        return;
    }
    Item message{itemOf(kind)};
    message.text = text;
    message.id = messageId;
    append(std::move(message));
}

void Transcript::updateTool(const QJsonObject &update, bool added)
{
    const QString id{update.value(u"toolCallId"_s).toString()};
    const auto found{std::ranges::find_if(m_items.crbegin(), m_items.crend(), [&id](const Item &item) {
        return item.kind == u"tool"_s && item.id == id;
    })};
    qsizetype row{std::distance(found, m_items.crend()) - 1};
    if (row < 0) {
        if (!added && !update.contains(u"title"_s)) {
            return;
        }
        Item tool{itemOf(u"tool"_s)};
        tool.id = id;
        tool.status = u"pending"_s;
        tool.toolKind = u"other"_s;
        append(std::move(tool));
        row = m_items.size() - 1;
    }
    Item &item{m_items[row]};
    if (update.value(u"title"_s).isString()) {
        item.title = update.value(u"title"_s).toString();
    }
    if (update.value(u"kind"_s).isString()) {
        item.toolKind = update.value(u"kind"_s).toString();
    }
    if (update.value(u"status"_s).isString()) {
        item.status = update.value(u"status"_s).toString();
    }
    if (update.value(u"content"_s).isArray()) {
        const QJsonArray content(update.value(u"content"_s).toArray());
        item.terminal = terminalOf(content);
        if (const auto session{std::ranges::find_if(
                content,
                [](const QJsonValue &block) { return block.toObject().value(u"type"_s).toString() == u"session"_s; }
            )};
            session != content.end()) {
            item.session = session->toObject().value(u"sessionId"_s).toString();
        }
        if (item.terminal.isEmpty()) {
            item.detail = toolContent(content);
        }
        if (Change change{changeOf(content)}; !change.path.isEmpty()) {
            item.detail = change.path + u"  "_s + quickSummary(change.before, change.after);
            item.change = std::move(change);
        }
    }
    if (item.detail.isEmpty() && update.value(u"locations"_s).isArray()) {
        item.detail = firstLocation(update.value(u"locations"_s).toArray());
    }
    QVariantList reached;
    if (update.value(u"locations"_s).isArray()) {
        for (const auto &value : update.value(u"locations"_s).toArray()) {
            const QJsonObject location{value.toObject()};
            // The protocol's lines are 1-based.
            const qint64 line{location.value(u"line"_s).toInteger(0)};
            reached.append(QVariantMap{
                {u"path"_s, location.value(u"path"_s).toString()},
                {u"line"_s, static_cast<qint32>(line - 1)},
            });
        }
    }
    const bool moved{!reached.isEmpty() && reached != item.locations};
    if (!reached.isEmpty()) {
        item.locations = std::move(reached);
    }
    const bool running{!settled(item.status)};
    const QVariantMap last{item.locations.isEmpty() ? QVariantMap{} : item.locations.last().toMap()};
    changed(row);
    if (moved && running) {
        emit placeReached(last.value(u"path"_s).toString(), last.value(u"line"_s).toInt());
    }
}

void Transcript::setPlan(const QJsonArray &entries)
{
    QVariantList list;
    for (const auto &value : entries) {
        const QJsonObject entry{value.toObject()};
        list.append(QVariantMap{
            {u"content"_s, entry.value(u"content"_s).toString()},
            {u"priority"_s, entry.value(u"priority"_s).toString()},
            {u"status"_s, entry.value(u"status"_s).toString()},
        });
    }
    // The turn's plan: after the last message of the user.
    for (qsizetype row{m_items.size() - 1}; row >= 0 && m_items.at(row).kind != u"user"_s; --row) {
        if (m_items.at(row).kind == u"plan"_s) {
            m_items[row].entries = std::move(list);
            changed(row);
            return;
        }
    }
    Item plan{itemOf(u"plan"_s)};
    plan.entries = std::move(list);
    append(std::move(plan));
}

qsizetype Transcript::rowOf(const QString &kind, const QString &id) const
{
    for (qsizetype row{m_items.size() - 1}; row >= 0; --row) {
        if (m_items.at(row).kind == kind && m_items.at(row).id == id) {
            return row;
        }
    }
    return -1;
}

void Transcript::updatePlan(const QJsonObject &plan)
{
    const QString planId{plan.value(u"planId"_s).toString()};
    QVariantList entries;
    for (const auto &value : plan.value(u"entries"_s).toArray()) {
        const QJsonObject entry{value.toObject()};
        entries.append(QVariantMap{
            {u"content"_s, entry.value(u"content"_s).toString()},
            {u"priority"_s, entry.value(u"priority"_s).toString()},
            {u"status"_s, entry.value(u"status"_s).toString()},
        });
    }
    // Markdown: its text.
    const QString text{
        plan.value(u"type"_s).toString() == u"markdown"_s ? plan.value(u"content"_s).toString() : QString{}
    };
    if (const qsizetype row{rowOf(u"plan"_s, planId)}; row >= 0) {
        m_items[row].entries = std::move(entries);
        m_items[row].text = text;
        changed(row);
        return;
    }
    Item item{itemOf(u"plan"_s)};
    item.id = planId;
    item.entries = std::move(entries);
    item.text = text;
    append(std::move(item));
}

void Transcript::removePlan(const QString &planId)
{
    const qsizetype row{rowOf(u"plan"_s, planId)};
    if (row < 0) {
        return;
    }
    beginRemoveRows({}, static_cast<int>(row), static_cast<int>(row));
    m_items.removeAt(row);
    endRemoveRows();
}

void Transcript::addAgentNotice(const QJsonObject &notice)
{
    Item item{itemOf(u"notice"_s)};
    item.text = notice.value(u"title"_s).toString();
    item.detail = notice.value(u"description"_s).toString();
    item.status = notice.value(u"severity"_s).toString(u"info"_s);
    append(std::move(item));
}

void Transcript::updateCompaction(const QJsonObject &update, bool chunk)
{
    const QString id{update.value(u"compactionId"_s).toString()};
    qsizetype row{rowOf(u"compaction"_s, id)};
    if (row < 0) {
        Item item{itemOf(u"compaction"_s)};
        item.id = id;
        item.status = u"in_progress"_s;
        append(std::move(item));
        row = m_items.size() - 1;
    }
    Item &item{m_items[row]};
    if (chunk) {
        item.detail += contentText(update.value(u"content"_s).toObject());
    } else {
        item.status = update.value(u"status"_s).toString(item.status);
        item.text = update.value(u"error"_s).toString();
        if (const QJsonArray summary(update.value(u"summary"_s).toArray()); !summary.isEmpty()) {
            QStringList parts;
            for (const auto &block : summary) {
                parts.append(contentText(block.toObject()));
            }
            item.detail = parts.join(QString{});
        }
    }
    changed(row);
}

void Transcript::updateSubagent(const QJsonObject &update)
{
    const QString id{update.value(u"sessionId"_s).toString()};
    qsizetype row{rowOf(u"subagent"_s, id)};
    if (row < 0) {
        Item item{itemOf(u"subagent"_s)};
        item.id = id;
        item.session = id;
        item.status = u"running"_s;
        append(std::move(item));
        row = m_items.size() - 1;
    }
    // Omitted: kept; null: cleared.
    Item &item{m_items[row]};
    if (update.contains(u"title"_s)) {
        item.title = update.value(u"title"_s).toString();
    }
    if (update.contains(u"description"_s)) {
        item.text = update.value(u"description"_s).toString();
    }
    if (update.contains(u"state"_s)) {
        item.status = update.value(u"state"_s).toObject().value(u"state"_s).toString();
    }
    changed(row);
}

void Transcript::updateMessage(const QJsonObject &update, bool chunk)
{
    const QString id{update.value(u"messageId"_s).toString()};
    qsizetype row{rowOf(u"message"_s, id)};
    if (row < 0) {
        append(itemOf(u"message"_s));
        row = m_items.size() - 1;
        m_items[row].id = id;
    }
    Item &item{m_items[row]};
    if (chunk) {
        item.text += contentText(update.value(u"content"_s).toObject());
        changed(row);
        return;
    }
    const QString sender{update.value(u"senderSessionId"_s).toString()};
    const QString recipient{update.value(u"recipientSessionId"_s).toString()};
    const bool outgoing{!sender.isEmpty() && sender == m_sessionId};
    item.detail = outgoing ? u"to"_s : u"from"_s;
    item.session = outgoing ? recipient : sender;
    if (update.value(u"content"_s).isArray()) {
        QStringList parts;
        for (const auto &block : update.value(u"content"_s).toArray()) {
            parts.append(contentText(block.toObject()));
        }
        item.text = parts.join(QString{});
    }
    changed(row);
}

QString Transcript::cancelRequest(const QVariant &requestId)
{
    const QJsonValue wanted{QJsonValue::fromVariant(requestId)};
    for (qsizetype row{0}; row < m_items.size(); ++row) {
        Item &item{m_items[row]};
        const bool asked{
            (item.kind == u"permission"_s || item.kind == u"edit"_s || item.kind == u"elicitation"_s) &&
            item.status == u"pending"_s
        };
        if (asked && QJsonValue::fromVariant(item.requestId) == wanted) {
            item.status = u"cancelled"_s;
            changed(row);
            return item.kind;
        }
    }
    return {};
}

void Transcript::append(Item item)
{
    const auto row{static_cast<qint32>(m_items.size())};
    beginInsertRows({}, row, row);
    m_items.append(std::move(item));
    endInsertRows();
}

void Transcript::changed(qsizetype row)
{
    const QModelIndex at{index(static_cast<qint32>(row))};
    emit dataChanged(at, at);
}

} // namespace kode::plugins::agents
