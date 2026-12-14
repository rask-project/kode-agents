#pragma once

#include "Registry.h"

#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace kode::plugins::agents
{

// The setting the agents are kept in (Kode's plugins/<id>/settings, as Plugin.setSetting's).
inline constexpr auto agentsKey = "plugins/agents/settings/agents";
// Whether the agents' edits wait for the user's review (on unless turned off).
inline constexpr auto reviewEditsKey = "plugins/agents/settings/reviewEdits";
// How many frames a video is sent as, at most (Media.h's kVideoFrames unless changed).
inline constexpr auto videoFramesKey = "plugins/agents/settings/videoFrames";

// An agent the user configured (docs/AGENTS.md, stage A1): how Kode starts
// it. `templateId` names the registry's entry it was filled from, empty for
// <Custom>; `arguments` is kept as typed, split as a shell would when the
// agent starts; `environment` holds NAME=value changes; `instructions` go to
// each session where the agent takes them (A5: systemPrompt). `download`: a
// binary distribution of the registry's entry, downloaded by Kode where the
// agent runs (A15): no executable.
struct AgentConfig {
    QString name;
    QString templateId;
    QString iconUrl;
    QString executable;
    QString arguments;
    QStringList environment;
    QString instructions;
    bool download{false};

    bool operator==(const AgentConfig &) const = default;
};

[[nodiscard]] QVariantMap toVariant(const AgentConfig &config);
[[nodiscard]] AgentConfig agentConfigFrom(const QVariantMap &map);

// The agents as the setting keeps them: a JSON array in a string (macOS's
// QSettings reads a list of dictionaries back as an empty string list).
[[nodiscard]] QString agentsToJson(const QList<AgentConfig> &agents);
[[nodiscard]] QList<AgentConfig> agentsFromJson(const QString &json);

// The registry's entry as a configuration: its name, icon and command (a binary
// distribution: `download`, this Mac's build's arguments and environment).
[[nodiscard]] AgentConfig fromTemplate(const Agent &agent);

// Arguments joined so splitArguments() gives them back: quoted where a space,
// a quote or a backslash would split them otherwise.
[[nodiscard]] QString joinArguments(const QStringList &arguments);
[[nodiscard]] QStringList splitArguments(const QString &arguments);

// The NAME=value lines as a process's environment changes (a line without a
// name left out).
[[nodiscard]] QVariantMap environmentChanges(const QStringList &lines);

} // namespace kode::plugins::agents
