#pragma once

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

} // namespace kode::plugins::agents
