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
// changes — kept only when saved. The registry is downloaded after the
// consent (asked once, remembered); Refresh fetches it again.
ColumnLayout {
    id: page

    readonly property var entry: AgentRegistry.agents >= 0 ? AgentRegistry.templateOf(ConfiguredAgents.templateId) : ({})
    readonly property real fieldWidth: Math.max(220, page.width * 0.55)
    readonly property bool dark: Application.styleHints.colorScheme === Qt.ColorScheme.Dark

    component AgentIcon: Item {
        id: agentIcon

        property string url
        property string title

        implicitWidth: 20
        implicitHeight: 20

        Component.onCompleted: AgentRegistry.requestIcon(agentIcon.url, SystemColors.label)
        onUrlChanged: AgentRegistry.requestIcon(agentIcon.url, SystemColors.label)

        Image {
            id: iconImage

            anchors.fill: parent
            // iconRevision: read again when an icon arrives.
            source: AgentRegistry.iconRevision >= 0 ? AgentRegistry.iconPath(agentIcon.url, SystemColors.label) : ""
            sourceSize: Qt.size(40, 40)
            fillMode: Image.PreserveAspectFit
            visible: iconImage.status === Image.Ready
        }
        Rectangle {
            anchors.fill: parent
            radius: 5
            color: Qt.alpha(SystemColors.label, 0.12)
            visible: iconImage.status !== Image.Ready

            Text {
                anchors.centerIn: parent
                text: agentIcon.title.charAt(0).toUpperCase()
                color: SystemColors.secondaryLabel
                font.pixelSize: 11
            }
        }
    }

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

    RowLayout {
        Layout.fillWidth: true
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

                implicitWidth: ListView.view.width
                label: agentRow.name
                detail: agentRow.executable
                monospaceDetail: true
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
        visible: ConfiguredAgents.editing

        FormRow {
            label: qsTr("Template")
            detail: page.entry.id !== undefined && page.entry.program === "" ? qsTr("Distributed as a binary: install it (%1), then choose its executable.").arg(page.entry.repository) : ""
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
}
