pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Layouts

import Rask.Controls
import Rask.Platform

import KodePlugins.Agents

// The Agent page (docs/AGENTS.md, stage A2), a panel page: the window's
// folder's conversation with an agent — pick one of those configured, a new
// session or a past one, the prompt (Return sends, ⇧Return a new line), the
// agent's messages (Markdown, through the Markdown plugin's MarkdownView),
// thoughts, tool calls and plan as they stream, its permission requests as
// buttons; Stop ends the turn.
Item {
    id: page

    // The window's, from Kode.
    property url folder

    readonly property Chat chat: Chats.at(page.folder)
    readonly property bool running: page.chat.state === "ready" || page.chat.state === "busy" || page.chat.state === "starting" || page.chat.state === "authenticate"
    // The Markdown plugin's view (this one's dependency); plain text without it.
    readonly property Component markdownView: Qt.createComponent("KodePlugins.Markdown", "MarkdownView")

    component PlainView: TextEdit {
        property string markdown

        readOnly: true
        selectByMouse: true
        wrapMode: TextEdit.Wrap
        text: markdown
        color: SystemColors.label
        selectionColor: SystemColors.selectedTextBackground
    }

    function symbolOf(kind: string): string {
        switch (kind) {
        case "read":
            return "doc.text";
        case "edit":
            return "pencil";
        case "delete":
            return "trash";
        case "move":
            return "arrow.right.doc.on.clipboard";
        case "search":
            return "magnifyingglass";
        case "execute":
            return "terminal";
        case "think":
            return "brain";
        case "fetch":
            return "globe";
        default:
            return "wrench.and.screwdriver";
        }
    }

    function statusSymbol(status: string): string {
        switch (status) {
        case "completed":
            return "checkmark.circle.fill";
        case "in_progress":
            return "circle.lefthalf.filled";
        case "failed":
            return "xmark.octagon";
        case "cancelled":
            return "minus.circle";
        default:
            return "circle";
        }
    }

    function send() {
        page.chat.send(prompt.text);
        prompt.clear();
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 6

        RowLayout {
            Layout.fillWidth: true
            spacing: 4

            ComboBox {
                id: agentBox

                Layout.fillWidth: true
                model: ConfiguredAgents
                textRole: "name"
                enabled: !page.running
                displayText: page.running ? page.chat.agentName : (count > 0 ? currentText : qsTr("No agents: Settings > Plugins > Agents"))
            }
            BarButton {
                icon.name: "plus.bubble"
                toolTip: qsTr("New Session")
                enabled: agentBox.count > 0 && page.chat.state !== "starting"
                onClicked: page.chat.start(page.running ? agentBox.indexOfValue(page.chat.agentName) : agentBox.currentIndex)
            }
            BarButton {
                icon.name: "clock.arrow.circlepath"
                toolTip: qsTr("Past Sessions")
                enabled: page.chat.sessions.length > 0
                onClicked: sessionsMenu.active = true
            }
            BarButton {
                icon.name: "stop.circle"
                toolTip: qsTr("End %1").arg(page.chat.agentName)
                visible: page.running
                onClicked: page.chat.stop()
            }
        }

        Label {
            Layout.fillWidth: true
            visible: text !== ""
            wrapMode: Text.Wrap
            font.pixelSize: 11
            color: page.chat.state === "failed" ? "#e5534b" : SystemColors.secondaryLabel
            text: page.chat.state === "starting" ? qsTr("Starting %1…").arg(page.chat.agentName) : page.chat.state === "failed" || page.chat.state === "authenticate" ? page.chat.error : page.chat.state === "stopped" && agentBox.count > 0 ? qsTr("Pick an agent and start a session.") : ""
        }

        // The agent asks to sign in: its ways.
        Flow {
            Layout.fillWidth: true
            visible: page.chat.state === "authenticate"
            spacing: 6

            Repeater {
                model: page.chat.authMethods

                delegate: Button {
                    required property var modelData

                    text: modelData.name
                    onClicked: page.chat.authenticate(modelData.id)

                    HelpTag {
                        text: parent.modelData.description ?? ""
                    }
                }
            }
        }

        ListView {
            id: messages

            property bool following: true

            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 10
            model: page.chat.transcript
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: OverlayScrollBar {}
            onMovementEnded: messages.following = messages.atYEnd
            onContentHeightChanged: {
                if (messages.following)
                    Qt.callLater(messages.positionViewAtEnd);
            }

            delegate: Item {
                id: row

                required property int index
                required property string kind
                required property string text
                required property string title
                required property string status
                required property string toolKind
                required property string detail
                required property var entries

                property bool open: false

                width: ListView.view.width - 6
                implicitHeight: view.implicitHeight
                height: implicitHeight

                Loader {
                    id: view

                    width: parent.width
                    sourceComponent: row.kind === "user" ? userView : row.kind === "agent" ? agentView : row.kind === "thought" ? thoughtView : row.kind === "tool" ? toolView : row.kind === "plan" ? planView : row.kind === "permission" ? permissionView : noticeView
                }

                Component {
                    id: userView

                    Rectangle {
                        implicitHeight: userText.implicitHeight + 12
                        radius: 8
                        color: Qt.alpha(SystemColors.controlAccent, 0.18)

                        PlainView {
                            id: userText

                            x: 8
                            y: 6
                            width: parent.width - 16
                            markdown: row.text
                        }
                    }
                }

                Component {
                    id: agentView

                    Loader {
                        id: markdown

                        sourceComponent: page.markdownView.status === Component.Ready ? page.markdownView : plainView

                        Binding {
                            target: markdown.item
                            property: "markdown"
                            value: row.text
                        }
                        Binding {
                            target: markdown.item
                            property: "width"
                            value: markdown.width
                        }
                    }
                }

                Component {
                    id: plainView

                    PlainView {}
                }

                Component {
                    id: thoughtView

                    Label {
                        text: row.open ? row.text : row.text.split("\n")[0]
                        wrapMode: Text.Wrap
                        elide: row.open ? Text.ElideNone : Text.ElideRight
                        maximumLineCount: row.open ? 10000 : 1
                        font.italic: true
                        font.pixelSize: 11
                        color: SystemColors.secondaryLabel

                        TapHandler {
                            onTapped: row.open = !row.open
                        }
                    }
                }

                Component {
                    id: toolView

                    ColumnLayout {
                        spacing: 2

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            IconImage {
                                name: page.symbolOf(row.toolKind)
                                sourceSize.width: 13
                                sourceSize.height: 13
                                color: SystemColors.secondaryLabel
                            }
                            Label {
                                Layout.fillWidth: true
                                text: row.title
                                elide: Text.ElideRight
                                font.pixelSize: 12
                            }
                            IconImage {
                                name: page.statusSymbol(row.status)
                                sourceSize.width: 12
                                sourceSize.height: 12
                                color: row.status === "failed" ? "#e5534b" : row.status === "completed" ? "#57ab5a" : SystemColors.secondaryLabel
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            Layout.leftMargin: 19
                            visible: row.detail !== ""
                            text: row.detail
                            wrapMode: Text.Wrap
                            elide: Text.ElideRight
                            maximumLineCount: row.open ? 10000 : 3
                            font.family: "Menlo"
                            font.pixelSize: 10
                            color: SystemColors.secondaryLabel

                            TapHandler {
                                onTapped: row.open = !row.open
                            }
                        }
                    }
                }

                Component {
                    id: planView

                    ColumnLayout {
                        spacing: 3

                        Label {
                            text: qsTr("Plan")
                            font.bold: true
                            font.pixelSize: 11
                            color: SystemColors.secondaryLabel
                        }
                        Repeater {
                            model: row.entries

                            delegate: RowLayout {
                                id: entry

                                required property var modelData

                                Layout.fillWidth: true
                                spacing: 6

                                IconImage {
                                    Layout.alignment: Qt.AlignTop
                                    name: page.statusSymbol(entry.modelData.status)
                                    sourceSize.width: 12
                                    sourceSize.height: 12
                                    color: entry.modelData.status === "completed" ? "#57ab5a" : SystemColors.secondaryLabel
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: entry.modelData.content
                                    wrapMode: Text.Wrap
                                    font.pixelSize: 12
                                    font.strikeout: entry.modelData.status === "completed"
                                    color: entry.modelData.status === "completed" ? SystemColors.secondaryLabel : SystemColors.label
                                }
                            }
                        }
                    }
                }

                Component {
                    id: permissionView

                    Rectangle {
                        implicitHeight: permission.implicitHeight + 16
                        radius: 8
                        color: "transparent"
                        border.width: 1
                        border.color: Qt.alpha(SystemColors.label, 0.2)

                        ColumnLayout {
                            id: permission

                            x: 8
                            y: 8
                            width: parent.width - 16
                            spacing: 6

                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Allow: %1?").arg(row.title)
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                            }
                            Flow {
                                Layout.fillWidth: true
                                visible: row.status === "pending"
                                spacing: 6

                                Repeater {
                                    model: row.entries

                                    delegate: Button {
                                        required property var modelData

                                        text: modelData.name
                                        highlighted: modelData.kind === "allow_once"
                                        onClicked: page.chat.answerPermission(row.index, modelData.optionId, modelData.name)
                                    }
                                }
                            }
                            Label {
                                visible: row.status !== "pending"
                                text: row.status === "answered" ? row.text : qsTr("Cancelled")
                                font.pixelSize: 11
                                color: SystemColors.secondaryLabel
                            }
                        }
                    }
                }

                Component {
                    id: noticeView

                    Label {
                        text: row.text
                        wrapMode: Text.Wrap
                        horizontalAlignment: Text.AlignHCenter
                        font.pixelSize: 11
                        color: SystemColors.secondaryLabel
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 4

            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(120, Math.max(32, prompt.implicitHeight))

                TextArea {
                    id: prompt

                    enabled: page.chat.state === "ready" || page.chat.state === "busy"
                    placeholderText: page.chat.state === "ready" || page.chat.state === "busy" ? qsTr("Ask %1…").arg(page.chat.agentName) : ""
                    wrapMode: TextEdit.Wrap
                    Keys.onReturnPressed: event => {
                        if (event.modifiers & Qt.ShiftModifier) {
                            event.accepted = false;
                        } else if (page.chat.state === "ready") {
                            page.send();
                        }
                    }
                }
            }
            BarButton {
                Layout.alignment: Qt.AlignBottom
                icon.name: page.chat.state === "busy" ? "stop.circle.fill" : "arrow.up.circle.fill"
                toolTip: page.chat.state === "busy" ? qsTr("Stop") : qsTr("Send")
                enabled: page.chat.state === "busy" || (page.chat.state === "ready" && prompt.text.trim() !== "")
                onClicked: page.chat.state === "busy" ? page.chat.cancel() : page.send()
            }
        }
    }

    // Made when clicked, gone when closed.
    Loader {
        id: sessionsMenu

        active: false
        sourceComponent: Menu {
            id: menu

            popupType: Popup.Native

            Component.onCompleted: Qt.callLater(menu.popup)
            onClosed: Qt.callLater(() => sessionsMenu.active = false)

            Instantiator {
                model: page.chat.sessions

                delegate: MenuItem {
                    required property var modelData

                    text: qsTr("%1 — %2").arg(modelData.title ?? qsTr("Untitled")).arg(modelData.agent)
                    onTriggered: page.chat.load(modelData.id)
                }

                onObjectAdded: (index, object) => menu.insertItem(index, object)
                onObjectRemoved: (index, object) => menu.removeItem(object)
            }
        }
    }
}
