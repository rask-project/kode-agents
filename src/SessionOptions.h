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
[[nodiscard]] bool hasCategory(const QVariantList &options, const QString &category);

// available_commands_update's commands: each {name, description, hint}.
[[nodiscard]] QVariantList commandsFrom(const QJsonArray &commands);
// The commands a prompt being typed may complete: while it is a '/' and a
// name's start, those whose name starts so (the best first), else none.
[[nodiscard]] QVariantList commandsMatching(const QVariantList &commands, const QString &text);

// A turn's line: its duration, the tokens the agent wrote and their rate
// while it wrote them (`estimated`: counted from its text).
[[nodiscard]] QString turnStats(qint64 turnMs, qint64 writingMs, qint64 tokens, bool estimated);
// The context in use and the session's cost, as usage_update tells them.
[[nodiscard]] QString contextUsage(qint64 used, qint64 size, double cost, const QString &currency);
// Tokens as a short count: 950, 12.3k, 1.2M.
[[nodiscard]] QString shortCount(qint64 count);

} // namespace kode::plugins::agents
