#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <expected>

namespace kode::plugins::agents
{

// The agent's forms (docs/AGENTS.md, stage A7: elicitation/create), pure.

// requestedSchema's properties as fields, the required ones first: each {name, title,
// description, kind, required, options: [{value, title}], minimum, maximum, minLength,
// maxLength, pattern, minItems, maxItems, default}. `kind`: text, email, uri, date,
// date-time, choice, number, integer, boolean or multiple.
[[nodiscard]] QVariantList formFields(const QJsonObject &requestedSchema);
// The fields' first values: their defaults.
[[nodiscard]] QVariantMap defaultValues(const QVariantList &fields);
// The answer's content from what was typed or chosen (each field's value by its name: text,
// a bool, a list of values), checked against the fields; or what is wrong, the first of it.
[[nodiscard]] std::expected<QJsonObject, QString> formContent(const QVariantList &fields, const QVariantMap &values);

// Qwen Code's questions (a permission's toolCall._meta.qwenQuestions: {question, header,
// options: [{label, description}], multiSelect}) as fields: each a choice, or a multiple one, by
// its index, and an "Other" text field beside it ("<index>.other").
[[nodiscard]] QVariantList questionFields(const QJsonArray &questions);
// Their answers as Qwen Code reads them, from formContent(): each by its index, the labels
// chosen joined, what was typed as Other after them; unanswered ones left out.
[[nodiscard]] QJsonObject questionAnswers(const QJsonObject &content, qsizetype questions);

} // namespace kode::plugins::agents
