#include "Transcript.h"

#include "Elicitation.h"

#include "ClientFiles.h"

#include <QJsonArray>

#include <algorithm>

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

} // namespace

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

Transcript::Transcript(QObject *parent) : QAbstractListModel{parent} {}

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

void Transcript::addStats(const QString &text)
{
    Item stats{itemOf(u"stats"_s)};
    stats.text = text;
    append(std::move(stats));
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
    changed(row);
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
