pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

import Rask.Controls
import Rask.Dialogs
import Rask.Platform

import KodePlugins.Agents

// Settings > Plugins > Agents (docs/AGENTS.md, A0–A1): the ACP's registry
// with Add beside it, the agents configured under them filling the page; Add
// or a click on one opens its form below, sharing the height — template from
// the registry (or <Custom>), name, executable, arguments, environment
// changes, instructions (A5: added to the agent's own in each session) — kept
// only when saved. The registry is downloaded after the
// consent (asked once, remembered); Refresh fetches it again.
ColumnLayout {
    id: page

    readonly property var entry: AgentRegistry.agents >= 0 ? AgentRegistry.templateOf(ConfiguredAgents.templateId) : ({})
    readonly property real fieldWidth: Math.max(220, page.width * 0.55)
    readonly property bool dark: Application.styleHints.colorScheme === Qt.ColorScheme.Dark
    // 0: the agents; 1: the MCP servers given to them (A9).
    property int section: 0

    // Kode's settings page gives the height to a page that fills it.
    Layout.fillHeight: true
    spacing: 12

    Component.onCompleted: {
        AgentRegistry.load();
        if (AgentRegistry.consent === "")
            consent.open();
    }
    Component.onDestruction: ConfiguredAgents.cancel()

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

    SegmentedControl {
        Layout.alignment: Qt.AlignHCenter
        segments: [qsTr("Agents"), qsTr("MCP Servers")]
        currentIndex: page.section
        onActivated: index => page.section = index
    }

    // The MCP servers' page, made while shown.
    Loader {
        Layout.fillWidth: true
        Layout.fillHeight: true
        active: page.section === 1
        visible: active
        source: "McpServersPage.qml"
    }

    FormGroup {
        Layout.fillWidth: true
        visible: page.section === 0

        FormRow {
            label: qsTr("Review the agents' edits")
            detail: qsTr("A change waits in the Agent page until you accept it; Review shows it in the diff view. Not in a mode that writes without asking (YOLO).")
            showSeparator: false

            Switch {
                checked: ConfiguredAgents.reviewEdits
                onToggled: ConfiguredAgents.reviewEdits = checked
            }
        }
        FormRow {
            label: qsTr("Frames per video")
            detail: qsTr("A video is sent as a link to its file and, to an agent that takes images, a frame every 2 seconds, at most this many.")

            SpinBox {
                from: 1
                to: 64
                value: ConfiguredAgents.videoFrames
                onValueModified: ConfiguredAgents.videoFrames = value
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        visible: page.section === 0
        spacing: 10

        FormGroup {
            FormRow {
                label: qsTr("Agent Registry")
                detail: AgentRegistry.fetching ? qsTr("Downloading…") : AgentRegistry.error !== "" ? AgentRegistry.error : AgentRegistry.consent === "block" ? qsTr("Blocked — Refresh to be asked again.") : AgentRegistry.agents > 0 ? qsTr("%1 agents from agentclientprotocol.com").arg(AgentRegistry.agents) : qsTr("Not loaded")
                showSeparator: false

                Button {
                    text: qsTr("Refresh")
                    enabled: !AgentRegistry.fetching
                    onClicked: {
                        if (AgentRegistry.consent === "allow") {
                            AgentRegistry.fetchOnce();
                        } else {
                            AgentRegistry.setConsent("");
                            consent.open();
                        }
                    }
                }
            }
        }
        Button {
            Layout.preferredWidth: 96
            text: qsTr("Add")
            onClicked: ConfiguredAgents.add()
        }
    }

    // The agents configured, as a FormGroup that fills the height left.
    Rectangle {
        visible: page.section === 0
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 120
        radius: 10
        color: page.dark ? Qt.rgba(1, 1, 1, 0.05) : "#ffffff"
        border.width: 1
        border.color: page.dark ? Qt.rgba(1, 1, 1, 0.1) : Qt.rgba(0, 0, 0, 0.1)

        ListView {
            id: agentList

            anchors.fill: parent
            anchors.margins: 1
            clip: true
            model: ConfiguredAgents
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: OverlayScrollBar {}

            delegate: FormRow {
                id: agentRow

                required property int index
                required property string name
                required property string iconUrl
                required property string executable
                required property bool download

                implicitWidth: ListView.view.width
                label: agentRow.name
                detail: agentRow.executable
                monospaceDetail: !agentRow.download
                showSeparator: agentRow.index > 0
                selectable: true
                highlighted: ConfiguredAgents.editing && ConfiguredAgents.editedRow === agentRow.index
                onClicked: ConfiguredAgents.edit(agentRow.index)

                leading: AgentIcon {
                    url: agentRow.iconUrl
                    title: agentRow.name
                }
            }

            Label {
                anchors.centerIn: parent
                visible: agentList.count === 0
                text: qsTr("No agents yet: Add one, from the registry or your own.")
                color: SystemColors.secondaryLabel
            }
        }
    }

    // The agent being added or edited: kept by Save, dropped by Cancel.
    FormGroup {
        visible: page.section === 0 && ConfiguredAgents.editing

        FormRow {
            label: qsTr("Template")
            detail: ConfiguredAgents.download ? qsTr("Downloaded by Kode when it starts, for this Mac or the folder's host, and again when the registry has a new version.") : page.entry.id !== undefined && page.entry.program === "" ? qsTr("Not distributed for macOS or Linux: install it (%1), then choose its executable.").arg(page.entry.repository) : ""
            showSeparator: false

            ComboBox {
                id: templateBox

                Layout.preferredWidth: page.fieldWidth
                model: AgentRegistry
                textRole: "title"
                valueRole: "id"
                currentIndex: AgentRegistry.agents >= 0 ? AgentRegistry.rowOf(ConfiguredAgents.templateId) : 0
                onActivated: index => ConfiguredAgents.applyTemplate(index === 0 ? {} : AgentRegistry.templateOf(templateBox.valueAt(index)))

                delegate: ItemDelegate {
                    id: templateItem

                    required property int index
                    required property string title
                    required property string description
                    required property string iconUrl
                    required property bool custom
                    required property bool startable

                    width: ListView.view.width
                    highlighted: templateBox.highlightedIndex === templateItem.index

                    contentItem: RowLayout {
                        spacing: 8

                        AgentIcon {
                            visible: !templateItem.custom
                            url: templateItem.iconUrl
                            title: templateItem.title
                        }
                        Label {
                            Layout.fillWidth: true
                            text: templateItem.title
                            elide: Text.ElideRight
                        }
                        Label {
                            visible: !templateItem.startable && !templateItem.custom
                            text: qsTr("binary")
                            font.pixelSize: 10
                            color: SystemColors.tertiaryLabel
                        }
                    }

                    HelpTag {
                        text: templateItem.description
                    }
                }
            }
        }
        FormRow {
            label: qsTr("Name")

            FilledTextField {
                Layout.preferredWidth: page.fieldWidth
                clearable: false
                placeholderText: qsTr("Required")
                text: ConfiguredAgents.name
                onTextEdited: ConfiguredAgents.name = text
            }
        }
        FormRow {
            visible: !ConfiguredAgents.download
            label: qsTr("Executable")
            detail: ConfiguredAgents.executableStatus

            FilledTextField {
                Layout.preferredWidth: page.fieldWidth - chooseButton.width - 8
                clearable: false
                placeholderText: qsTr("Required")
                font.family: "Menlo"
                text: ConfiguredAgents.executable
                onTextChanged: {
                    if (!activeFocus)
                        cursorPosition = 0;
                }
                onTextEdited: ConfiguredAgents.executable = text
            }
            Button {
                id: chooseButton

                text: qsTr("Choose…")
                onClicked: executableDialog.active = true
            }
        }
        FormRow {
            label: qsTr("Arguments")

            FilledTextField {
                Layout.preferredWidth: page.fieldWidth
                clearable: false
                font.family: "Menlo"
                text: ConfiguredAgents.arguments
                onTextChanged: {
                    if (!activeFocus)
                        cursorPosition = 0;
                }
                onTextEdited: ConfiguredAgents.arguments = text
            }
        }
        FormRow {
            label: qsTr("Environment changes")
            detail: ConfiguredAgents.environment.length > 0 ? ConfiguredAgents.environment.join(", ") : qsTr("No changes to apply.")
            monospaceDetail: ConfiguredAgents.environment.length > 0

            Button {
                text: qsTr("Change…")
                onClicked: environmentSheet.active = true
            }
        }
        FormRow {
            label: qsTr("Instructions")
            detail: ConfiguredAgents.instructions !== "" ? ConfiguredAgents.instructions.split("\n")[0] : qsTr("Added to the agent's own in each session, where it takes them.")

            Button {
                text: qsTr("Change…")
                onClicked: instructionsSheet.active = true
            }
        }
        FormRow {
            leading: Button {
                visible: ConfiguredAgents.editedRow >= 0
                text: qsTr("Remove")
                onClicked: ConfiguredAgents.removeEdited()
            }

            Button {
                text: qsTr("Cancel")
                onClicked: ConfiguredAgents.cancel()
            }
            Button {
                text: qsTr("Save")
                highlighted: true
                enabled: ConfiguredAgents.savable
                onClicked: ConfiguredAgents.save()
            }
        }
    }

    Loader {
        id: executableDialog

        active: false
        sourceComponent: FileDialog {
            title: qsTr("Choose the Agent's Executable")
            onAccepted: {
                ConfiguredAgents.setExecutableFile(selectedFile);
                executableDialog.active = false;
            }
            onRejected: executableDialog.active = false
            Component.onCompleted: open()
        }
    }

    Loader {
        id: environmentSheet

        active: false
        sourceComponent: Sheet {
            id: sheet

            maximumWidth: 520
            onOpened: environmentText.forceActiveFocus()
            onClosed: Qt.callLater(() => environmentSheet.active = false)
            Component.onCompleted: open()

            contentItem: ColumnLayout {
                spacing: 12

                Label {
                    text: qsTr("Environment Changes")
                    font.bold: true
                    color: SystemColors.label
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("One NAME=value a line, added to the agent's environment when it starts.")
                    wrapMode: Text.Wrap
                    color: SystemColors.secondaryLabel
                    font.pixelSize: 11
                }
                ScrollView {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 160

                    TextArea {
                        id: environmentText

                        font.family: "Menlo"
                        placeholderText: "ANTHROPIC_MODEL=claude-opus-5-5"
                        text: ConfiguredAgents.environment.join("\n")
                    }
                }
                RowLayout {
                    Layout.alignment: Qt.AlignRight
                    spacing: 8

                    Button {
                        text: qsTr("Cancel")
                        onClicked: sheet.close()
                    }
                    Button {
                        text: qsTr("OK")
                        highlighted: true
                        onClicked: {
                            ConfiguredAgents.setEnvironmentText(environmentText.text);
                            sheet.close();
                        }
                    }
                }
            }
        }
    }

    Loader {
        id: instructionsSheet

        active: false
        sourceComponent: Sheet {
            id: instructionsSheetItem

            maximumWidth: 520
            onOpened: instructionsText.forceActiveFocus()
            onClosed: Qt.callLater(() => instructionsSheet.active = false)
            Component.onCompleted: open()

            contentItem: ColumnLayout {
                spacing: 12

                Label {
                    text: qsTr("Instructions")
                    font.bold: true
                    color: SystemColors.label
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Sent with each new session, added to the agent's own instructions. Agents that do not take them ignore them.")
                    wrapMode: Text.Wrap
                    color: SystemColors.secondaryLabel
                    font.pixelSize: 11
                }
                ScrollView {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 200

                    TextArea {
                        id: instructionsText

                        wrapMode: TextEdit.Wrap
                        placeholderText: qsTr("Answer in Portuguese. Keep comments short.")
                        text: ConfiguredAgents.instructions
                    }
                }
                RowLayout {
                    Layout.alignment: Qt.AlignRight
                    spacing: 8

                    Button {
                        text: qsTr("Cancel")
                        onClicked: instructionsSheetItem.close()
                    }
                    Button {
                        text: qsTr("OK")
                        highlighted: true
                        onClicked: {
                            ConfiguredAgents.instructions = instructionsText.text;
                            instructionsSheetItem.close();
                        }
                    }
                }
            }
        }
    }
}
