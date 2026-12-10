pragma ComponentBehavior: Bound

import QtQml

import Kode.Sdk
import KodePlugins.Agents

// The plugin's service, made on its first command: Ask Agent (docs/AGENTS.md,
// stage A12) from the editor's right-click menu or its shortcut.
PluginService {
    id: service

    Command {
        name: "agents.ask"
        onTriggered: {
            Chats.at(Workspace.folder).ask();
            service.Plugin.showPage("AgentPage");
        }
    }
}
