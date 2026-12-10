#include "AgentConfig.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

QString quoted(const QString &argument)
{
    const bool plain{!argument.isEmpty() && std::ranges::none_of(argument, [](QChar c) {
        return c.isSpace() || c == u'"' || c == u'\'' || c == u'\\';
    })};
    if (plain) {
        return argument;
    }
    QString escaped{argument};
    escaped.replace(u"\""_s, u"\"\"\""_s);
    return u"\""_s + escaped + u"\""_s;
}

} // namespace

QVariantMap toVariant(const AgentConfig &config)
{
    return {
        {u"name"_s, config.name},
        {u"templateId"_s, config.templateId},
        {u"iconUrl"_s, config.iconUrl},
        {u"executable"_s, config.executable},
        {u"arguments"_s, config.arguments},
        {u"environment"_s, config.environment},
        {u"instructions"_s, config.instructions},
        {u"download"_s, config.download},
    };
}

AgentConfig agentConfigFrom(const QVariantMap &map)
{
    return AgentConfig{
        .name = map.value(u"name"_s).toString(),
        .templateId = map.value(u"templateId"_s).toString(),
        .iconUrl = map.value(u"iconUrl"_s).toString(),
        .executable = map.value(u"executable"_s).toString(),
        .arguments = map.value(u"arguments"_s).toString(),
        .environment = map.value(u"environment"_s).toStringList(),
        .instructions = map.value(u"instructions"_s).toString(),
        .download = map.value(u"download"_s).toBool(),
    };
}

QString agentsToJson(const QList<AgentConfig> &agents)
{
    QJsonArray array;
    for (const AgentConfig &agent : agents) {
        array.append(QJsonObject::fromVariantMap(toVariant(agent)));
    }
    return QString::fromUtf8(QJsonDocument{array}.toJson(QJsonDocument::Compact));
}

QList<AgentConfig> agentsFromJson(const QString &json)
{
    const QJsonArray array(QJsonDocument::fromJson(json.toUtf8()).array());
    QList<AgentConfig> agents;
    agents.reserve(array.size());
    std::ranges::transform(array, std::back_inserter(agents), [](const auto &value) {
        return agentConfigFrom(value.toObject().toVariantMap());
    });
    return agents;
}

AgentConfig fromTemplate(const Agent &agent)
{
    AgentConfig config{
        .name = agent.name,
        .templateId = agent.id,
        .iconUrl = agent.iconUrl,
        .executable = agent.program,
        .arguments = joinArguments(agent.arguments),
        .environment = {},
        .instructions = {},
        .download = downloads(agent),
    };
    if (config.download) {
        const Binary binary{binaryFor(agent, u"darwin-aarch64"_s, false).value_or(agent.binaries.first())};
        config.arguments = joinArguments(binary.arguments);
        config.environment = binary.environment;
    }
    return config;
}

QString joinArguments(const QStringList &arguments)
{
    QStringList quotedArguments;
    quotedArguments.reserve(arguments.size());
    std::ranges::transform(arguments, std::back_inserter(quotedArguments), quoted);
    return quotedArguments.join(u' ');
}

QStringList splitArguments(const QString &arguments)
{
    return QProcess::splitCommand(arguments);
}

QVariantMap environmentChanges(const QStringList &lines)
{
    QVariantMap changes;
    for (const QString &line : lines) {
        const qsizetype equals{line.indexOf(u'=')};
        const QString name{(equals < 0 ? line : line.left(equals)).trimmed()};
        if (!name.isEmpty()) {
            changes.insert(name, equals < 0 ? QString{} : line.mid(equals + 1));
        }
    }
    return changes;
}

} // namespace kode::plugins::agents
