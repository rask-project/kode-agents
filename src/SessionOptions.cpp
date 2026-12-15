#include "SessionOptions.h"

#include <QCoreApplication>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

QVariantMap choiceOf(const QJsonObject &value)
{
    return {
        {u"value"_s, value.value(u"value"_s).toString()},
        {u"name"_s, value.value(u"name"_s).toString()},
        {u"description"_s, value.value(u"description"_s).toString()},
    };
}

QVariantList choicesOf(const QJsonArray &options)
{
    QVariantList choices;
    for (const auto &item : options) {
        const QJsonObject option{item.toObject()};
        if (!option.contains(u"group"_s)) {
            choices.append(choiceOf(option));
            continue;
        }
        for (const auto &grouped : option.value(u"options"_s).toArray()) {
            choices.append(choiceOf(grouped.toObject()));
        }
    }
    return choices;
}

QString nameOf(const QVariantList &choices, const QString &value)
{
    const auto found{std::ranges::find_if(choices, [&value](const QVariant &choice) {
        return choice.toMap().value(u"value"_s).toString() == value;
    })};
    return found == choices.end() ? value : found->toMap().value(u"name"_s).toString();
}

QString tr(const char *text)
{
    return QCoreApplication::translate("Chat", text);
}

} // namespace

QVariantList configOptionsFrom(const QJsonArray &options)
{
    QVariantList list;
    for (const auto &item : options) {
        const QJsonObject option{item.toObject()};
        if (option.value(u"type"_s).toString() != u"select"_s) {
            continue;
        }
        const QVariantList choices(choicesOf(option.value(u"options"_s).toArray()));
        const QString current{option.value(u"currentValue"_s).toString()};
        list.append(QVariantMap{
            {u"id"_s, option.value(u"id"_s).toString()},
            {u"name"_s, option.value(u"name"_s).toString()},
            {u"description"_s, option.value(u"description"_s).toString()},
            {u"category"_s, option.value(u"category"_s).toString()},
            {u"currentValue"_s, current},
            {u"currentName"_s, nameOf(choices, current)},
            {u"options"_s, choices},
        });
    }
    return list;
}

QVariantMap optionFromModes(const QJsonObject &modes)
{
    const QJsonArray available(modes.value(u"availableModes"_s).toArray());
    if (available.isEmpty()) {
        return {};
    }
    QVariantList choices;
    for (const auto &item : available) {
        const QJsonObject mode{item.toObject()};
        choices.append(QVariantMap{
            {u"value"_s, mode.value(u"id"_s).toString()},
            {u"name"_s, mode.value(u"name"_s).toString()},
            {u"description"_s, mode.value(u"description"_s).toString()},
        });
    }
    const QString current{modes.value(u"currentModeId"_s).toString()};
    return {
        {u"id"_s, QString::fromLatin1(modesOption)},
        {u"name"_s, tr("Mode")},
        {u"description"_s, QString{}},
        {u"category"_s, u"mode"_s},
        {u"currentValue"_s, current},
        {u"currentName"_s, nameOf(choices, current)},
        {u"options"_s, choices},
    };
}

QVariantList withValue(QVariantList options, const QString &id, const QString &value)
{
    for (QVariant &item : options) {
        QVariantMap option{item.toMap()};
        if (option.value(u"id"_s).toString() != id) {
            continue;
        }
        option.insert(u"currentValue"_s, value);
        option.insert(u"currentName"_s, nameOf(option.value(u"options"_s).toList(), value));
        item = option;
    }
    return options;
}

QVariantList withMode(QVariantList options, const QString &value)
{
    const auto mode{std::ranges::find_if(options, [](const QVariant &option) {
        return option.toMap().value(u"category"_s).toString() == u"mode"_s;
    })};
    if (mode == options.end()) {
        return options;
    }
    const QString id{mode->toMap().value(u"id"_s).toString()};
    return withValue(std::move(options), id, value);
}

bool hasCategory(const QVariantList &options, const QString &category)
{
    return std::ranges::any_of(options, [&category](const QVariant &option) {
        return option.toMap().value(u"category"_s).toString() == category;
    });
}

bool writesWithoutAsking(const QVariantList &options)
{
    static const QStringList modes{
        u"yolo"_s,
        u"auto-edit"_s,
        u"autoEdit"_s,
        u"acceptEdits"_s,
        u"bypassPermissions"_s,
        u"full-access"_s,
    };
    const auto mode{std::ranges::find_if(options, [](const QVariant &option) {
        return option.toMap().value(u"category"_s).toString() == u"mode"_s;
    })};
    return mode != options.end() && modes.contains(mode->toMap().value(u"currentValue"_s).toString());
}

QVariantList commandsFrom(const QJsonArray &commands)
{
    QVariantList list;
    for (const auto &item : commands) {
        const QJsonObject command{item.toObject()};
        list.append(QVariantMap{
            {u"name"_s, command.value(u"name"_s).toString()},
            {u"description"_s, command.value(u"description"_s).toString()},
            {u"hint"_s, command.value(u"input"_s).toObject().value(u"hint"_s).toString()},
        });
    }
    return list;
}

QVariantList commandsMatching(const QVariantList &commands, const QString &text)
{
    if (!text.startsWith(u'/') || std::ranges::any_of(text, [](QChar c) { return c.isSpace(); })) {
        return {};
    }
    const QString typed{text.mid(1)};
    QVariantList starting;
    QVariantList holding;
    for (const QVariant &command : commands) {
        const QString name{command.toMap().value(u"name"_s).toString()};
        if (name.startsWith(typed, Qt::CaseInsensitive)) {
            starting.append(command);
        } else if (name.contains(typed, Qt::CaseInsensitive)) {
            holding.append(command);
        }
    }
    return starting + holding;
}

QString shortCount(qint64 count)
{
    constexpr qint64 thousand{1000};
    constexpr qint64 million{1000000};
    if (count < thousand) {
        return QString::number(count);
    }
    if (count < million) {
        return QString::number(static_cast<double>(count) / thousand, 'f', count < 10 * thousand ? 1 : 0) + u"k"_s;
    }
    return QString::number(static_cast<double>(count) / million, 'f', 1) + u"M"_s;
}

void WritingMeter::add(qint64 atMs, qint64 characters) noexcept
{
    m_characters += characters;
    if (m_lastMs >= 0 && atMs - m_lastMs <= burstGapMs) {
        m_burstMs += atMs - m_lastMs;
        m_burstCharacters += characters;
    }
    m_lastMs = atMs;
}

double WritingMeter::rate() const noexcept
{
    constexpr double second{1000.0};
    if (m_burstMs < minimumMs) {
        return 0;
    }
    return static_cast<double>(estimatedTokens(m_burstCharacters)) * second / static_cast<double>(m_burstMs);
}

qint64 estimatedTokens(qint64 characters) noexcept
{
    constexpr qint64 charactersPerToken{4};
    return (characters + charactersPerToken - 1) / charactersPerToken;
}

QString turnStats(qint64 turnMs, qint64 tokens, bool estimated, double rate)
{
    constexpr double second{1000.0};
    const QString duration{QString::number(static_cast<double>(turnMs) / second, 'f', 1) + u" s"_s};
    if (tokens <= 0) {
        return duration;
    }
    const QString approximately{estimated ? u"~"_s : QString{}};
    QString line{duration + u" · "_s + approximately + tr("%1 tokens").arg(shortCount(tokens))};
    if (rate > 0) {
        line += u" · ~"_s + tr("%1 tokens/s").arg(QString::number(rate, 'f', 0));
    }
    return line;
}

QString contextUsage(qint64 used, qint64 size, double cost, const QString &currency)
{
    QString text;
    if (size > 0) {
        text = tr("%1 of %2").arg(shortCount(used), shortCount(size));
    }
    if (!currency.isEmpty()) {
        const QString amount{
            currency == u"USD"_s ? u"$"_s + QString::number(cost, 'f', 2)
                                 : QString::number(cost, 'f', 2) + u" "_s + currency
        };
        text += (text.isEmpty() ? QString{} : u" · "_s) + amount;
    }
    return text;
}

} // namespace kode::plugins::agents
