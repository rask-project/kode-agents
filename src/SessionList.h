#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QVariantList>

namespace kode::plugins::agents
{

// The past sessions the page lists (docs/AGENTS.md, stage A5), pure: each
// {id, agent, title, updated, listed, deletable, named} — `listed` by the
// agent (session/list), `deletable` there (session/delete), `named` by the
// user.

// The sessions of session/list's answer, `agent`'s.
[[nodiscard]] QVariantList listedSessions(const QJsonArray &sessions, const QString &agent, bool deletable);
// The plugin's own and the agents' lists as one, by id, newest first: an agent's
// entry takes the plugin's title where the user named it, or where the agent has none.
[[nodiscard]] QVariantList mergedSessions(const QVariantList &own, const QVariantList &listed);
// The client's instructions as a session's systemPrompt (appended to the agent's own).
[[nodiscard]] QJsonObject systemPrompt(const QString &instructions);

} // namespace kode::plugins::agents
