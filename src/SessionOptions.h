#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QVariant>

namespace kode::plugins::agents
{

// The id of the option made from a session's modes (the ACP's older API), for
// an agent without a config option of the mode category.
inline constexpr auto modesOption = "_kode.modes";

// A session's config options (session/new's configOptions,
// config_option_update): the select ones, each {id, name, description,
// category, currentValue, currentName, options: [{value, name, description}]},
// their groups flattened, in the agent's order.
[[nodiscard]] QVariantList configOptionsFrom(const QJsonArray &options);
// Its modes ({currentModeId, availableModes}) as one option; empty: none.
[[nodiscard]] QVariantMap optionFromModes(const QJsonObject &modes);
// `options` with `id`'s value set to `value` (its currentName too).
[[nodiscard]] QVariantList withValue(QVariantList options, const QString &id, const QString &value);
// `options` with the mode's value set to `value` (current_mode_update): its option of the mode
// category, whether made from the modes or the agent's own (Qwen Code's "mode").
[[nodiscard]] QVariantList withMode(QVariantList options, const QString &value);
[[nodiscard]] bool hasCategory(const QVariantList &options, const QString &category);
// Whether the session's mode (its option of the mode category) lets the agent write without asking:
// Qwen Code's and Gemini CLI's yolo and auto-edit, Claude Code's acceptEdits and bypassPermissions,
// Codex's full-access. Its writes are then made, not held for review.
[[nodiscard]] bool writesWithoutAsking(const QVariantList &options);

// available_commands_update's commands: each {name, description, hint}.
[[nodiscard]] QVariantList commandsFrom(const QJsonArray &commands);
// The commands a prompt being typed may complete: while it is a '/' and a
// name's start, those whose name starts so (the best first), else none.
[[nodiscard]] QVariantList commandsMatching(const QVariantList &commands, const QString &text);

// How fast an agent writes: its text's pieces as they arrive in a turn, timed
// only within bursts — a gap longer than burstGapMs is a pause (a tool running,
// a tool call being written, the next request's prompt being read), left out
// with the piece that ends it.
class WritingMeter
{
public:
    static constexpr qint64 burstGapMs{750};
    // Less writing than this timed says nothing (an agent that sends its text in a few pieces).
    static constexpr qint64 minimumMs{1000};

    void reset() noexcept { *this = {}; }
    void add(qint64 atMs, qint64 characters) noexcept;
    [[nodiscard]] qint64 characters() const noexcept { return m_characters; }
    // Tokens a second within the bursts, from their characters (the turn's tokens count
    // tool calls' input too, which is not written as text); 0: not measured.
    [[nodiscard]] double rate() const noexcept;

private:
    qint64 m_lastMs{-1};
    qint64 m_characters{0};
    qint64 m_burstCharacters{0};
    qint64 m_burstMs{0};
};

// ~4 characters a token, where the agent does not tell its tokens.
[[nodiscard]] qint64 estimatedTokens(qint64 characters) noexcept;
// A turn's line: its duration, the tokens the agent wrote (`estimated`: counted from its text)
// and, estimated, their rate while it wrote (0: none).
[[nodiscard]] QString turnStats(qint64 turnMs, qint64 tokens, bool estimated, double rate);
// The context in use and the session's cost, as usage_update tells them.
[[nodiscard]] QString contextUsage(qint64 used, qint64 size, double cost, const QString &currency);
// Tokens as a short count: 950, 12.3k, 1.2M.
[[nodiscard]] QString shortCount(qint64 count);

} // namespace kode::plugins::agents
