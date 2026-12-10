#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <QVariantMap>
#include <optional>

namespace kode::plugins::agents
{

// What Kode answers for an agent's files and terminals (docs/AGENTS.md, stage
// A3), the parts without Kode: pure, what the tests reach.

// A line run that differs between two texts (the SDK's LineChange).
struct LineRun {
    qint64 before{0};
    qint64 beforeCount{0};
    qint64 after{0};
    qint64 afterCount{0};
};

// A replacement in a text (the SDK's Edit).
struct TextEdit {
    qint64 position{0};
    qint64 count{0};
    QString text;
};

// `folder`'s path where the agent runs (its cwd): here, or on its host; none: the home folder.
[[nodiscard]] QString folderPath(const QUrl &folder);
// An agent's absolute path as a file of `folder`'s place: here, or on its host (ssh://).
[[nodiscard]] QUrl fileUrl(const QUrl &folder, const QString &path);
// `text`'s lines from `line` (1-based; 0: the first) up to `limit` of them (0: all), as
// fs/read_text_file answers.
[[nodiscard]] QString linesOf(const QString &text, qint64 line, qint64 limit);
// The edits that make `before` into `after`, from the line runs that differ: one per run, by
// position, apart.
[[nodiscard]] QList<TextEdit> editsFor(const QString &before, const QString &after, const QList<LineRun> &runs);
// The changes of a write left out in Kode's review, for the agent: "lines 3–4 and 9 of your
// content", by the lines of what it wrote (a removal: "the removal after line 5").
[[nodiscard]] QString rejectedLines(const QList<LineRun> &rejected);
// "+12 −3": the lines an edit adds and removes.
[[nodiscard]] QString changeSummary(const QList<LineRun> &runs);
// `output` kept within `limit` bytes of UTF-8 by dropping its start at a character's
// boundary (terminal/output's outputByteLimit); whether it dropped any.
[[nodiscard]] bool keepWithin(QByteArray &output, qint64 limit);

// A program run on a host with `environment` (empty: unset), which a host's
// process does not take: through env(1).
struct HostCommand {
    QString program;
    QStringList arguments;
};
[[nodiscard]] HostCommand
withEnvironment(const QString &program, const QStringList &arguments, const QVariantMap &environment);

// Lines added and removed from `before` to `after` as "+N −M", the lines both
// start and end with left out (an agent's edit: a snippet or a file).
[[nodiscard]] QString quickSummary(const QString &before, const QString &after);
// The file as an agent's edit leaves it: `oldText` replaced by `newText` once in
// `file`; empty when `oldText` is not in it (made already, or another text).
[[nodiscard]] std::optional<QString> applied(const QString &file, const QString &oldText, const QString &newText);

} // namespace kode::plugins::agents
