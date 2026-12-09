#include "Registry.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <optional>

using namespace Qt::StringLiterals;

namespace kode::plugins::agents
{
namespace
{

// One distribution's package and args as a command: the `program`'s entry
// ("npx" or "uvx") with its package and args.
void applyPackage(const QJsonObject &distribution, const QString &program, Agent &agent)
{
    const QJsonObject entry{distribution.value(program).toObject()};
    const QString package{entry.value(u"package"_s).toString()};
    if (package.isEmpty()) {
        return;
    }
    agent.program = program;
    agent.arguments = {package};
    const QJsonArray args(entry.value(u"args"_s).toArray());
    for (const auto &value : args) {
        const QString argument{value.toString()};
        if (!argument.isEmpty()) {
            agent.arguments.append(argument);
        }
    }
}

std::optional<Agent> readAgent(const QJsonObject &object)
{
    Agent agent;
    agent.id = object.value(u"id"_s).toString();
    agent.name = object.value(u"name"_s).toString();
    agent.version = object.value(u"version"_s).toString();
    if (agent.id.isEmpty() || agent.name.isEmpty()) {
        return std::nullopt;
    }
    agent.description = object.value(u"description"_s).toString();
    agent.repository = object.value(u"repository"_s).toString();
    agent.iconUrl = object.value(u"icon"_s).toString();
    const QJsonObject distribution{object.value(u"distribution"_s).toObject()};
    applyPackage(distribution, u"npx"_s, agent);
    if (agent.program.isEmpty()) {
        applyPackage(distribution, u"uvx"_s, agent);
    }
    return agent;
}

} // namespace

bool parseRegistry(QByteArrayView json, QList<Agent> &agents)
{
    const QJsonDocument document{QJsonDocument::fromJson(QByteArray{json})};
    if (!document.isObject() || !document.object().contains(u"agents"_s)) {
        return false;
    }
    agents.clear();
    const QJsonArray list(document.object().value(u"agents"_s).toArray());
    for (const auto &value : list) {
        if (const auto agent = readAgent(value.toObject())) {
            agents.append(*agent);
        }
    }
    return true;
}

} // namespace kode::plugins::agents