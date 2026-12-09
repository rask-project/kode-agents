#pragma once

#include <QByteArrayView>
#include <QList>
#include <QString>
#include <QStringList>

namespace kode::plugins::agents
{

// One agent of the ACP's registry (registry.json,
// https://cdn.agentclientprotocol.com): what it is and how to start it.
// Only the npx and uvx distributions are started here (docs/AGENTS.md, A0):
// a binary distribution's archive is not downloaded, `program` stays empty
// and the agent is listed with where to get it (`repository`).
struct Agent {
    QString id;
    QString name;
    QString version;
    QString description;
    QString repository;
    QString iconUrl;
    // "npx" or "uvx" with its package and args; empty: not startable here.
    QString program;
    QStringList arguments;
};

// The registry's agents, in its order; false when the bytes are not a
// registry. An agent without an id or a name is left out.
[[nodiscard]] bool parseRegistry(QByteArrayView json, QList<Agent> &agents);

} // namespace kode::plugins::agents