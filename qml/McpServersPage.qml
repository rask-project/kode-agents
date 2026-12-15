pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts

import Rask.Controls
import Rask.Platform

import KodePlugins.Agents

// Settings > Plugins > Agents > MCP Servers (docs/AGENTS.md, A9): the servers
// given to the agents' sessions, as the agents' list; Add or a click on one
// opens its form below — stdio (a command, its arguments, environment
// changes) or http and sse (a URL, headers, a secret one kept in the
// Keychain), for all agents or some — kept only when saved.
ColumnLayout {
    id: page

    readonly property real fieldWidth: Math.max(220, page.width * 0.55)
    readonly property bool dark: Application.styleHints.colorScheme === Qt.ColorScheme.Dark

    spacing: 12

    Component.onDestruction: McpServerList.cancel()

    RowLayout {
        Layout.fillWidth: true
        spacing: 10

        Label {
            Layout.fillWidth: true
            text: qsTr("Given to each new session of the agents, where they take them: an agent on a host runs a stdio server there.")
            wrapMode: Text.Wrap
            font.pixelSize: 11
            color: SystemColors.secondaryLabel
        }
        Button {
            Layout.preferredWidth: 96
            text: qsTr("Add")
            onClicked: McpServerList.add()
        }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 120
        radius: 10
        color: page.dark ? Qt.rgba(1, 1, 1, 0.05) : "#ffffff"
        border.width: 1
        border.color: page.dark ? Qt.rgba(1, 1, 1, 0.1) : Qt.rgba(0, 0, 0, 0.1)

        ListView {
            id: serverList

            anchors.fill: parent
            anchors.margins: 1
            clip: true
            model: McpServerList
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: OverlayScrollBar {}

            delegate: FormRow {
                id: serverRow

                required property int index
                required property string name
                required property string type
                required property string summary
                required property string agents

                implicitWidth: ListView.view.width
                label: qsTr("%1 · %2").arg(serverRow.name, serverRow.type)
                detail: serverRow.summary + " — " + serverRow.agents
                monospaceDetail: true
                showSeparator: serverRow.index > 0
                selectable: true
                highlighted: McpServerList.editing && McpServerList.editedRow === serverRow.index
                onClicked: McpServerList.edit(serverRow.index)
            }

            Label {
                anchors.centerIn: parent
                visible: serverList.count === 0
                text: qsTr("No MCP servers yet.")
                color: SystemColors.secondaryLabel
            }
        }
    }

    FormGroup {
        visible: McpServerList.editing
        Layout.fillWidth: true

        FormRow {
            label: qsTr("Name")

            FilledTextField {
                Layout.preferredWidth: page.fieldWidth
                clearable: false
                placeholderText: qsTr("Required, one of a kind")
                text: McpServerList.name
                onTextEdited: McpServerList.name = text
            }
        }
        FormRow {
            label: qsTr("Transport")

            SegmentedControl {
                segments: ["stdio", "http", "sse"]
                currentIndex: ["stdio", "http", "sse"].indexOf(McpServerList.type)
                onActivated: index => McpServerList.type = ["stdio", "http", "sse"][index]
            }
        }
        FormRow {
            visible: McpServerList.type === "stdio"
            label: qsTr("Command")
            detail: qsTr("An absolute path; on a host, the host's.")

            FilledTextField {
                Layout.preferredWidth: page.fieldWidth - chooseButton.width - 8
                clearable: false
                placeholderText: qsTr("Required")
                font.family: "Menlo"
                text: McpServerList.command
                onTextEdited: McpServerList.command = text
            }
            Button {
                id: chooseButton

                text: qsTr("Choose…")
                onClicked: commandDialog.active = true
            }
        }
        FormRow {
            visible: McpServerList.type === "stdio"
            label: qsTr("Arguments")

            FilledTextField {
                Layout.preferredWidth: page.fieldWidth
                clearable: false
                font.family: "Menlo"
                text: McpServerList.arguments
                onTextEdited: McpServerList.arguments = text
            }
        }
        FormRow {
            visible: McpServerList.type === "stdio"
            label: qsTr("Environment")
            detail: McpServerList.environment.length > 0 ? McpServerList.environment.join(", ") : qsTr("No changes.")
            monospaceDetail: McpServerList.environment.length > 0

            Button {
                text: qsTr("Change…")
                onClicked: environmentSheet.active = true
            }
        }
        FormRow {
            visible: McpServerList.type !== "stdio"
            label: qsTr("URL")

            FilledTextField {
                Layout.preferredWidth: page.fieldWidth
                clearable: false
                placeholderText: qsTr("https://")
                font.family: "Menlo"
                text: McpServerList.url
                onTextEdited: McpServerList.url = text
            }
        }
        FormRow {
            visible: McpServerList.type !== "stdio"
            label: qsTr("Headers")
            detail: qsTr("A secret one's value is kept in the Keychain.")

            Button {
                text: qsTr("Add Header")
                onClicked: McpServerList.addHeader()
            }
        }
        Repeater {
            model: McpServerList.type !== "stdio" ? McpServerList.headers : []

            delegate: FormRow {
                id: headerRow

                required property int index
                required property var modelData

                function update(name: string, value: string, secret: bool) {
                    McpServerList.setHeader(headerRow.index, name, value, secret);
                }

                FilledTextField {
                    id: headerName

                    Layout.preferredWidth: 140
                    clearable: false
                    placeholderText: qsTr("Name")
                    font.family: "Menlo"
                    text: headerRow.modelData.name
                    onTextEdited: headerRow.update(text, headerValue.text, headerSecret.checked)
                }
                FilledTextField {
                    id: headerValue

                    Layout.fillWidth: true
                    clearable: false
                    placeholderText: headerRow.modelData.stored ? qsTr("Kept in the Keychain") : qsTr("Value")
                    echoMode: headerSecret.checked ? TextInput.Password : TextInput.Normal
                    font.family: "Menlo"
                    text: headerRow.modelData.value
                    onTextEdited: headerRow.update(headerName.text, text, headerSecret.checked)
                }
                CheckBox {
                    id: headerSecret

                    text: qsTr("Secret")
                    checked: headerRow.modelData.secret
                    onToggled: headerRow.update(headerName.text, headerValue.text, checked)
                }
                Button {
                    text: qsTr("Remove")
                    onClicked: McpServerList.removeHeader(headerRow.index)
                }
            }
        }
        FormRow {
            visible: McpServerList.type !== "stdio"
            label: qsTr("Sign-in")
            detail: {
                if (McpServerList.signInError !== "")
                    return McpServerList.signInError;
                switch (McpServerList.signInState) {
                case "signedIn":
                    return qsTr("Signed in: every agent gets it, on a host too.");
                case "signingIn":
                    return qsTr("Waiting for the browser…");
                case "signedOut":
                    return qsTr("For a server that asks for it (OAuth): Kode signs in once for every agent.");
                default:
                    return qsTr("Save the server first.");
                }
            }

            Button {
                visible: McpServerList.signInState === "signedIn"
                text: qsTr("Sign Out")
                onClicked: McpServerList.signOut()
            }
            Button {
                enabled: McpServerList.signInState === "signedOut" || McpServerList.signInState === "signedIn"
                text: McpServerList.signInState === "signedIn" ? qsTr("Sign In Again…") : qsTr("Sign In…")
                onClicked: McpServerList.signIn()
            }
        }
        FormRow {
            label: qsTr("For")

            ColumnLayout {
                spacing: 2

                CheckBox {
                    text: qsTr("All agents")
                    checked: McpServerList.agents.length === 0
                    onToggled: McpServerList.setForAllAgents(checked)
                }
                Repeater {
                    model: McpServerList.agents.length > 0 ? McpServerList.agentNames : []

                    delegate: CheckBox {
                        required property string modelData

                        leftPadding: 20
                        text: modelData
                        checked: McpServerList.agents.includes(modelData)
                        onToggled: McpServerList.setForAgent(modelData, checked)
                    }
                }
            }
        }
        FormRow {
            visible: McpServerList.error !== ""
            label: McpServerList.error
        }
        FormRow {
            leading: Button {
                visible: McpServerList.editedRow >= 0
                text: qsTr("Remove")
                onClicked: McpServerList.removeEdited()
            }

            Button {
                text: qsTr("Cancel")
                onClicked: McpServerList.cancel()
            }
            Button {
                text: qsTr("Save")
                highlighted: true
                enabled: McpServerList.savable
                onClicked: McpServerList.save()
            }
        }
    }

    Loader {
        id: commandDialog

        active: false
        sourceComponent: FileDialog {
            title: qsTr("Choose the Server's Command")
            onAccepted: {
                McpServerList.setCommandFile(selectedFile);
                commandDialog.active = false;
            }
            onRejected: commandDialog.active = false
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
                    text: qsTr("One NAME=value a line, added to the server's environment.")
                    wrapMode: Text.Wrap
                    color: SystemColors.secondaryLabel
                    font.pixelSize: 11
                }
                ScrollView {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 140

                    TextArea {
                        id: environmentText

                        font.family: "Menlo"
                        text: McpServerList.environment.join("\n")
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
                            McpServerList.setEnvironmentText(environmentText.text);
                            sheet.close();
                        }
                    }
                }
            }
        }
    }
}
