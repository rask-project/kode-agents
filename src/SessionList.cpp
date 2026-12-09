#include "SessionList.h"

#include <QDateTime>
#include <QHash>
#include <QVariantMap>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

QDateTime updatedOf(const QVariant &session)
{
    return QDateTime::fromString(session.toMap().value(u"updated"_s).toString(), Qt::ISODateWithMs);
}

QVariantMap joined(QVariantMap listed, const QVariantMap &own)
{
    const QString title{listed.value(u"title"_s).toString()};
    if (own.value(u"named"_s).toBool() || title.isEmpty()) {
        listed.insert(u"title"_s, own.value(u"title"_s));
        listed.insert(u"named"_s, own.value(u"named"_s));
    }
    if (updatedOf(own) > updatedOf(listed)) {
        listed.insert(u"updated"_s, own.value(u"updated"_s));
    }
    return listed;
}

} // namespace

QVariantList listedSessions(const QJsonArray &sessions, const QString &agent, bool deletable)
{
    QVariantList listed;
    for (const auto &value : sessions) {
        const QJsonObject session{value.toObject()};
        const QString id{session.value(u"sessionId"_s).toString()};
        if (id.isEmpty()) {
            continue;
        }
        QVariantMap entry{
            {u"id"_s, id},
            {u"agent"_s, agent},
            {u"updated"_s, session.value(u"updatedAt"_s).toString()},
            {u"listed"_s, true},
            {u"deletable"_s, deletable},
        };
        if (const QString title{session.value(u"title"_s).toString().trimmed()}; !title.isEmpty()) {
            entry.insert(u"title"_s, title);
        }
        listed.append(entry);
    }
    return listed;
}

QVariantList mergedSessions(const QVariantList &own, const QVariantList &listed)
{
    QHash<QString, QVariantMap> owned;
    for (const QVariant &session : own) {
        const QVariantMap entry{session.toMap()};
        owned.insert(entry.value(u"id"_s).toString(), entry);
    }
    QVariantList merged;
    merged.reserve(own.size() + listed.size());
    for (const QVariant &session : listed) {
        const QVariantMap entry{session.toMap()};
        const QString id{entry.value(u"id"_s).toString()};
        merged.append(owned.contains(id) ? joined(entry, owned.take(id)) : entry);
    }
    std::ranges::copy_if(own, std::back_inserter(merged), [&owned](const QVariant &session) {
        return owned.contains(session.toMap().value(u"id"_s).toString());
    });
    std::ranges::stable_sort(merged, [](const QVariant &a, const QVariant &b) { return updatedOf(a) > updatedOf(b); });
    return merged;
}

QJsonObject systemPrompt(const QString &instructions)
{
    return {
        {u"mode"_s, u"append"_s},
        {u"content"_s, QJsonArray{QJsonObject{{u"type"_s, u"text"_s}, {u"text"_s, instructions}}}},
    };
}

} // namespace kode::plugins::agents
