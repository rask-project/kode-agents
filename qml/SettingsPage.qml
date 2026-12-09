import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import Rask.Controls
import Rask.Dialogs
import Rask.Platform

import Kode.Sdk
import KodePlugins.Agents

// Settings > Plugins > Agents: the ACP's agent registry (docs/AGENTS.md,
// stage A0) — downloaded after the consent (asked once, remembered), listed
// with their icons; <Custom> first, an agent only a binary can start
// marked. Refresh fetches again.
ColumnLayout {
    id: page

    spacing: 6

    Component.onCompleted: {
        AgentRegistry.load();
        if (AgentRegistry.consent === "")
            consent.open();
    }

    // The consent: nothing is downloaded before it (Qt Creator's, as its
    // picker's).
    Alert {
        id: consent

        window: page.Window.window
        text: qsTr("Download Agent Registry")
        informativeText: qsTr("To list the available agents, Kode downloads the agent registry from agentclientprotocol.com.")
        buttons: [qsTr("Always Allow"), qsTr("Allow Once"), qsTr("Block")]
        onFinished: button => {
            if (button === 0) {
                AgentRegistry.setConsent("allow");
            } else if (button === 1) {
                AgentRegistry.fetchOnce();
            } else {
                AgentRegistry.setConsent("block");
            }
        }
    }

    FormGroup {
        FormRow {
            label: qsTr("Agent Registry")
            detail: AgentRegistry.fetching ? qsTr("Downloading…") : AgentRegistry.error !== "" ? AgentRegistry.error : AgentRegistry.consent === "block" ? qsTr("Blocked — Refresh to be asked again.") : AgentRegistry.agents > 0 ? qsTr("%1 agents").arg(AgentRegistry.agents) : qsTr("Not loaded")
            showSeparator: false

            Button {
                text: qsTr("Refresh")
                enabled: !AgentRegistry.fetching
                onClicked: {
                    if (AgentRegistry.consent === "block") {
                        AgentRegistry.setConsent("");
                        consent.open();
                    } else if (AgentRegistry.consent === "allow") {
                        AgentRegistry.fetchOnce();
                    }
                    // "": the consent is up.
                }
            }
        }
    }

    ListView {
        Layout.fillWidth: true
        Layout.preferredHeight: 300
        visible: count > 0
        clip: true
        spacing: 2
        model: AgentRegistry

        delegate: RowLayout {
            id: row
            width: ListView.view.width
            spacing: 10

            required property string title
            required property string description
            required property string iconUrl
            required property bool startable

            property string agentIcon: iconUrl

            Component.onCompleted: AgentRegistry.requestIcon(iconUrl, SystemColors.label)
            onAgentIconChanged: AgentRegistry.requestIcon(agentIcon, SystemColors.label)

            Item {
                Layout.preferredWidth: 20
                Layout.preferredHeight: 20

                Image {
                    id: icon

                    anchors.fill: parent
                    // iconRevision: read again when an icon arrives.
                    source: AgentRegistry.iconRevision >= 0 ? AgentRegistry.iconPath(row.iconUrl, SystemColors.label) : ""
                    sourceSize: Qt.size(56, 56)
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                    visible: status === Image.Ready
                }
                Rectangle {
                    anchors.fill: parent
                    radius: 6
                    color: Qt.alpha(SystemColors.label, 0.12)
                    visible: icon.status !== Image.Ready

                    Text {
                        anchors.centerIn: parent
                        text: row.title.charAt(0)
                        color: SystemColors.secondaryLabel
                        font.pixelSize: 13
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 1

                Label {
                    Layout.fillWidth: true
                    text: row.title
                    elide: Label.ElideRight
                }
                Label {
                    Layout.fillWidth: true
                    text: row.description
                    elide: Label.ElideRight
                    font.pixelSize: 11
                    color: SystemColors.secondaryLabel
                    visible: text !== ""
                }
            }

            Label {
                visible: !row.startable
                text: qsTr("binary")
                font.pixelSize: 10
                color: SystemColors.tertiaryLabel
            }
        }
    }
}
