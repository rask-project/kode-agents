#include "ClientFiles.h"

#include <QByteArray>
#include <QDir>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

// Where each line starts in `text`, and its end as the last.
QList<qint64> lineStarts(const QString &text)
{
    QList<qint64> starts{0};
    for (qsizetype at{text.indexOf(u'\n')}; at >= 0; at = text.indexOf(u'\n', at + 1)) {
        starts.append(at + 1);
    }
    if (starts.constLast() != text.size()) {
        starts.append(text.size());
    }
    return starts;
}

qint64 startOf(const QList<qint64> &starts, qint64 line)
{
    return starts.at(std::clamp<qsizetype>(line, 0, starts.size() - 1));
}

} // namespace

QString folderPath(const QUrl &folder)
{
    if (folder.isEmpty()) {
        return QDir::homePath();
    }
    return folder.isLocalFile() ? folder.toLocalFile() : folder.path();
}

QUrl fileUrl(const QUrl &folder, const QString &path)
{
    if (folder.isEmpty() || folder.isLocalFile()) {
        return QUrl::fromLocalFile(path);
    }
    QUrl url{folder};
    url.setPath(path);
    return url;
}

QString linesOf(const QString &text, qint64 line, qint64 limit)
{
    if (line <= 1 && limit <= 0) {
        return text;
    }
    const QList<qint64> starts{lineStarts(text)};
    const qint64 first{std::max<qint64>(line, 1) - 1};
    const qint64 last{limit <= 0 ? starts.size() : first + limit};
    const qint64 from{startOf(starts, first)};
    return text.mid(from, startOf(starts, last) - from);
}

QList<TextEdit> editsFor(const QString &before, const QString &after, const QList<LineRun> &runs)
{
    const QList<qint64> beforeStarts{lineStarts(before)};
    const QList<qint64> afterStarts{lineStarts(after)};
    QList<TextEdit> edits;
    edits.reserve(runs.size());
    std::ranges::transform(runs, std::back_inserter(edits), [&](const LineRun &run) {
        const qint64 from{startOf(beforeStarts, run.before)};
        const qint64 to{startOf(beforeStarts, run.before + run.beforeCount)};
        const qint64 textFrom{startOf(afterStarts, run.after)};
        const qint64 textTo{startOf(afterStarts, run.after + run.afterCount)};
        return TextEdit{.position = from, .count = to - from, .text = after.mid(textFrom, textTo - textFrom)};
    });
    return edits;
}

QString changeSummary(const QList<LineRun> &runs)
{
    qint64 added{0};
    qint64 removed{0};
    for (const LineRun &run : runs) {
        added += run.afterCount;
        removed += run.beforeCount;
    }
    return u"+%1 −%2"_s.arg(added).arg(removed);
}

QString rejectedLines(const QList<LineRun> &rejected)
{
    QStringList lines;
    QStringList removals;
    for (const LineRun &run : rejected) {
        if (run.afterCount <= 0) {
            removals.append(u"the removal after line %1"_s.arg(run.after));
        } else if (run.afterCount == 1) {
            lines.append(QString::number(run.after + 1));
        } else {
            lines.append(u"%1–%2"_s.arg(run.after + 1).arg(run.after + run.afterCount));
        }
    }
    const auto joined{[](QStringList parts) {
        const QString last{parts.takeLast()};
        return parts.isEmpty() ? last : parts.join(u", "_s) + u" and "_s + last;
    }};
    QStringList told;
    if (!lines.isEmpty()) {
        told.append(
            (lines.size() == 1 && !lines.first().contains(u'–') ? u"line "_s : u"lines "_s) + joined(lines) +
            u" of your content"_s
        );
    }
    if (!removals.isEmpty()) {
        told.append(joined(removals));
    }
    return told.join(u" and "_s);
}

bool keepWithin(QByteArray &output, qint64 limit)
{
    if (limit <= 0 || output.size() <= limit) {
        return false;
    }
    qsizetype drop{output.size() - limit};
    // Not inside a character: its continuation bytes are 10xxxxxx.
    constexpr quint8 continuationMask{0xC0U};
    constexpr quint8 continuation{0x80U};
    while (drop < output.size() && (static_cast<quint8>(output.at(drop)) & continuationMask) == continuation) {
        ++drop;
    }
    output.remove(0, drop);
    return true;
}

HostCommand withEnvironment(const QString &program, const QStringList &arguments, const QVariantMap &environment)
{
    if (environment.isEmpty()) {
        return {.program = program, .arguments = arguments};
    }
    QStringList command;
    for (const auto &[name, value] : environment.asKeyValueRange()) {
        const QString text{value.toString()};
        command += text.isEmpty() ? QStringList{u"-u"_s, name} : QStringList{name + u"="_s + text};
    }
    command.append(program);
    command += arguments;
    return {.program = u"env"_s, .arguments = command};
}

QString quickSummary(const QString &before, const QString &after)
{
    const QStringList old{before.isEmpty() ? QStringList{} : before.split(u'\n')};
    const QStringList made{after.isEmpty() ? QStringList{} : after.split(u'\n')};
    const auto shorter{std::min(old.size(), made.size())};
    qsizetype head{0};
    while (head < shorter && old.at(head) == made.at(head)) {
        ++head;
    }
    qsizetype tail{0};
    while (tail < shorter - head && old.at(old.size() - 1 - tail) == made.at(made.size() - 1 - tail)) {
        ++tail;
    }
    return u"+%1 −%2"_s.arg(made.size() - head - tail).arg(old.size() - head - tail);
}

std::optional<QString> applied(const QString &file, const QString &oldText, const QString &newText)
{
    if (oldText.isEmpty()) {
        return file.isEmpty() ? std::optional<QString>{newText} : std::nullopt;
    }
    const qsizetype at{file.indexOf(oldText)};
    if (at < 0) {
        return std::nullopt;
    }
    QString result{file};
    result.replace(at, oldText.size(), newText);
    return result;
}

} // namespace kode::plugins::agents
