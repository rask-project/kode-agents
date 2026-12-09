#include "Elicitation.h"

#include <QCoreApplication>
#include <QDate>
#include <QDateTime>
#include <QJsonArray>
#include <QLocale>
#include <QRegularExpression>
#include <QUrl>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

using Value = std::expected<QJsonValue, QString>;

QString tr(const char *text)
{
    return QCoreApplication::translate("Elicitation", text);
}

QVariantList enumOptions(const QJsonArray &values)
{
    QVariantList options;
    for (const auto &value : values) {
        options.append(QVariantMap{{u"value"_s, value.toString()}, {u"title"_s, value.toString()}});
    }
    return options;
}

QVariantList titledOptions(const QJsonArray &values)
{
    QVariantList options;
    for (const auto &value : values) {
        const QJsonObject option{value.toObject()};
        options.append(QVariantMap{
            {u"value"_s, option.value(u"const"_s).toString()},
            {u"title"_s, option.value(u"title"_s).toString(option.value(u"const"_s).toString())},
        });
    }
    return options;
}

// A choice's options: `enum` or `oneOf`; a multiple choice's: its items' `enum` or `anyOf`.
QVariantList optionsOf(const QJsonObject &property)
{
    const QJsonObject items{property.value(u"items"_s).toObject()};
    const QJsonObject from{property.value(u"type"_s).toString() == u"array"_s ? items : property};
    if (from.contains(u"enum"_s)) {
        return enumOptions(from.value(u"enum"_s).toArray());
    }
    return titledOptions(from.value(from.contains(u"oneOf"_s) ? u"oneOf"_s : u"anyOf"_s).toArray());
}

QString kindOf(const QJsonObject &property, bool hasOptions)
{
    const QString type{property.value(u"type"_s).toString()};
    if (type == u"array"_s) {
        return u"multiple"_s;
    }
    if (type == u"number"_s || type == u"integer"_s || type == u"boolean"_s) {
        return type;
    }
    if (hasOptions) {
        return u"choice"_s;
    }
    const QString format{property.value(u"format"_s).toString()};
    return format.isEmpty() ? u"text"_s : format;
}

bool isEmpty(const QVariant &value)
{
    if (value.typeId() == QMetaType::QStringList || value.typeId() == QMetaType::QVariantList) {
        return value.toStringList().isEmpty();
    }
    return value.toString().trimmed().isEmpty();
}

Value textValue(const QVariantMap &field, const QString &text)
{
    const QString title{field.value(u"title"_s).toString()};
    const QString kind{field.value(u"kind"_s).toString()};
    if (field.contains(u"minLength"_s) && text.size() < field.value(u"minLength"_s).toLongLong()) {
        return std::unexpected{
            tr("%1 takes %2 characters at least.").arg(title).arg(field.value(u"minLength"_s).toLongLong())
        };
    }
    if (field.contains(u"maxLength"_s) && text.size() > field.value(u"maxLength"_s).toLongLong()) {
        return std::unexpected{
            tr("%1 takes %2 characters at most.").arg(title).arg(field.value(u"maxLength"_s).toLongLong())
        };
    }
    if (const QString pattern{field.value(u"pattern"_s).toString()};
        !pattern.isEmpty() && !QRegularExpression{pattern}.match(text).hasMatch()) {
        return std::unexpected{tr("%1 is not in the form asked for.").arg(title)};
    }
    static const QRegularExpression email{u"^[^@\\s]+@[^@\\s]+\\.[^@\\s]+$"_s};
    const bool valid{
        kind == u"email"_s       ? email.match(text).hasMatch()
        : kind == u"uri"_s       ? QUrl{text, QUrl::StrictMode}.isValid() && !QUrl{text}.scheme().isEmpty()
        : kind == u"date"_s      ? QDate::fromString(text, Qt::ISODate).isValid()
        : kind == u"date-time"_s ? QDateTime::fromString(text, Qt::ISODateWithMs).isValid()
                                 : true
    };
    if (!valid) {
        return std::unexpected{tr("%1 is not a valid %2.").arg(title, kind)};
    }
    return QJsonValue{text};
}

Value numberValue(const QVariantMap &field, const QString &text)
{
    const QString title{field.value(u"title"_s).toString()};
    const bool integer{field.value(u"kind"_s).toString() == u"integer"_s};
    bool ok{false};
    double number{QLocale{}.toDouble(text.trimmed(), &ok)};
    if (!ok) {
        number = QLocale::c().toDouble(text.trimmed(), &ok);
    }
    if (!ok || (integer && number != static_cast<double>(static_cast<qint64>(number)))) {
        return std::unexpected{
            integer ? tr("%1 takes a whole number.").arg(title) : tr("%1 takes a number.").arg(title)
        };
    }
    if (field.contains(u"minimum"_s) && number < field.value(u"minimum"_s).toDouble()) {
        return std::unexpected{tr("%1 is %2 at least.").arg(title, field.value(u"minimum"_s).toString())};
    }
    if (field.contains(u"maximum"_s) && number > field.value(u"maximum"_s).toDouble()) {
        return std::unexpected{tr("%1 is %2 at most.").arg(title, field.value(u"maximum"_s).toString())};
    }
    return integer ? QJsonValue{static_cast<qint64>(number)} : QJsonValue{number};
}

bool offered(const QVariantMap &field, const QString &value)
{
    return std::ranges::any_of(field.value(u"options"_s).toList(), [&value](const QVariant &option) {
        return option.toMap().value(u"value"_s).toString() == value;
    });
}

Value multipleValue(const QVariantMap &field, const QStringList &chosen)
{
    const QString title{field.value(u"title"_s).toString()};
    if (!std::ranges::all_of(chosen, [&field](const QString &value) { return offered(field, value); })) {
        return std::unexpected{tr("%1 has a choice it does not offer.").arg(title)};
    }
    if (field.contains(u"minItems"_s) && chosen.size() < field.value(u"minItems"_s).toLongLong()) {
        return std::unexpected{tr("Choose %2 at least in %1.").arg(title).arg(field.value(u"minItems"_s).toLongLong())};
    }
    if (field.contains(u"maxItems"_s) && chosen.size() > field.value(u"maxItems"_s).toLongLong()) {
        return std::unexpected{tr("Choose %2 at most in %1.").arg(title).arg(field.value(u"maxItems"_s).toLongLong())};
    }
    return QJsonValue{QJsonArray::fromStringList(chosen)};
}

Value valueOf(const QVariantMap &field, const QVariant &value)
{
    const QString kind{field.value(u"kind"_s).toString()};
    if (kind == u"boolean"_s) {
        return QJsonValue{value.toBool()};
    }
    if (kind == u"multiple"_s) {
        return multipleValue(field, value.toStringList());
    }
    if (kind == u"number"_s || kind == u"integer"_s) {
        return numberValue(field, value.toString());
    }
    if (kind == u"choice"_s) {
        if (!offered(field, value.toString())) {
            return std::unexpected{tr("%1 has a choice it does not offer.").arg(field.value(u"title"_s).toString())};
        }
        return QJsonValue{value.toString()};
    }
    return textValue(field, value.toString());
}

void copyBounds(const QJsonObject &property, QVariantMap &field)
{
    for (const auto *const key : {"minimum", "maximum", "minLength", "maxLength", "pattern", "minItems", "maxItems"}) {
        if (const QString name{QString::fromLatin1(key)}; property.contains(name)) {
            field.insert(name, property.value(name).toVariant());
        }
    }
}

QString joined(const QJsonValue &value)
{
    if (!value.isArray()) {
        return value.toString();
    }
    QStringList chosen;
    for (const auto &each : value.toArray()) {
        chosen.append(each.toString());
    }
    return chosen.join(u", "_s);
}

} // namespace

QVariantList questionFields(const QJsonArray &questions)
{
    QVariantList fields;
    for (qsizetype index{0}; index < questions.size(); ++index) {
        const QJsonObject question{questions.at(index).toObject()};
        QVariantList options;
        for (const auto &value : question.value(u"options"_s).toArray()) {
            const QString label{value.toObject().value(u"label"_s).toString()};
            options.append(QVariantMap{{u"value"_s, label}, {u"title"_s, label}});
        }
        const QString header{question.value(u"header"_s).toString()};
        fields.append(QVariantMap{
            {u"name"_s, QString::number(index)},
            {u"title"_s, header.isEmpty() ? tr("Question %1").arg(index + 1) : header},
            {u"description"_s, question.value(u"question"_s).toString()},
            {u"kind"_s, question.value(u"multiSelect"_s).toBool() ? u"multiple"_s : u"choice"_s},
            {u"required"_s, false},
            {u"options"_s, options},
        });
        fields.append(QVariantMap{
            {u"name"_s, QString::number(index) + u".other"_s},
            {u"title"_s, tr("Other")},
            {u"description"_s, QString{}},
            {u"kind"_s, u"text"_s},
            {u"required"_s, false},
            {u"options"_s, QVariantList{}},
        });
    }
    return fields;
}

QJsonObject questionAnswers(const QJsonObject &content, qsizetype questions)
{
    QJsonObject answers;
    for (qsizetype index{0}; index < questions; ++index) {
        const QString key{QString::number(index)};
        QStringList parts;
        if (const QString chosen{joined(content.value(key))}; !chosen.isEmpty()) {
            parts.append(chosen);
        }
        if (const QString other{content.value(key + u".other"_s).toString().trimmed()}; !other.isEmpty()) {
            parts.append(other);
        }
        if (!parts.isEmpty()) {
            answers.insert(key, parts.join(u", "_s));
        }
    }
    return answers;
}

QVariantList formFields(const QJsonObject &requestedSchema)
{
    const QJsonObject properties{requestedSchema.value(u"properties"_s).toObject()};
    const QStringList required{requestedSchema.value(u"required"_s).toVariant().toStringList()};
    QVariantList fields;
    for (auto at{properties.begin()}; at != properties.end(); ++at) {
        const QJsonObject property{at.value().toObject()};
        const QVariantList options(optionsOf(property));
        QVariantMap field{
            {u"name"_s, at.key()},
            {u"title"_s, property.value(u"title"_s).toString(at.key())},
            {u"description"_s, property.value(u"description"_s).toString()},
            {u"kind"_s, kindOf(property, !options.isEmpty())},
            {u"required"_s, required.contains(at.key())},
            {u"options"_s, options},
        };
        if (property.contains(u"default"_s)) {
            field.insert(u"default"_s, property.value(u"default"_s).toVariant());
        }
        copyBounds(property, field);
        fields.append(field);
    }
    std::ranges::stable_partition(fields, [](const QVariant &field) {
        return field.toMap().value(u"required"_s).toBool();
    });
    return fields;
}

QVariantMap defaultValues(const QVariantList &fields)
{
    QVariantMap values;
    for (const QVariant &value : fields) {
        const QVariantMap field{value.toMap()};
        if (field.contains(u"default"_s)) {
            values.insert(field.value(u"name"_s).toString(), field.value(u"default"_s));
        }
    }
    return values;
}

std::expected<QJsonObject, QString> formContent(const QVariantList &fields, const QVariantMap &values)
{
    QJsonObject content;
    for (const QVariant &value : fields) {
        const QVariantMap field{value.toMap()};
        const QString name{field.value(u"name"_s).toString()};
        const QVariant given{values.value(name)};
        const bool boolean{field.value(u"kind"_s).toString() == u"boolean"_s};
        if (!boolean && isEmpty(given)) {
            if (field.value(u"required"_s).toBool()) {
                return std::unexpected{tr("%1 is required.").arg(field.value(u"title"_s).toString())};
            }
            continue;
        }
        const Value checked{valueOf(field, given)};
        if (!checked) {
            return std::unexpected{checked.error()};
        }
        content.insert(name, *checked);
    }
    return content;
}

} // namespace kode::plugins::agents
