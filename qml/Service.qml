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

    // A turn under way ends if Kode quits: asked about first.
    Connections {
        function onWorkingChanged() {
            service.Plugin.setActivity("working", Chats.working.join("\n"));
        }

        target: Chats
    }

    // A turn's end told while the user was elsewhere (A14), clicked: its window and session shown.
    Connections {
        function onNotificationActivated(tag: string) {
            const folder = Chats.activate(tag);
            if (folder.toString() === "")
                return;
            Workspace.openFolder(folder);
            Qt.callLater(() => service.Plugin.showPage("AgentPage"));
        }

        target: Workspace
    }
}
