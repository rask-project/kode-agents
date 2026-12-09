pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Layouts
import QtQuick.Templates as T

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
    readonly property bool dark: Application.styleHints.colorScheme === Qt.ColorScheme.Dark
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
                    sourceComponent: row.kind === "user" ? userView : row.kind === "agent" ? agentView : row.kind === "thought" ? thoughtView : row.kind === "tool" ? toolView : row.kind === "plan" ? planView : row.kind === "permission" ? permissionView : row.kind === "stats" ? statsView : noticeView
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
                    id: statsView

                    Label {
                        text: row.text
                        horizontalAlignment: Text.AlignRight
                        font.pixelSize: 10
                        font.features: {
                            "tnum": 1
                        }
                        color: SystemColors.tertiaryLabel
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

        // The agent's commands while a /name is typed: ↑↓ choose, Tab or Return complete.
        Rectangle {
            id: commandList

            property int current: 0
            property string dismissedFor
            readonly property var matches: prompt.activeFocus && prompt.text !== commandList.dismissedFor ? page.chat.commandsMatching(prompt.text) : []
            readonly property bool shown: matches.length > 0

            function complete() {
                prompt.text = "/" + commandList.matches[commandList.current].name + " ";
                prompt.cursorPosition = prompt.length;
            }

            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(commandColumn.implicitHeight, 6 * 34) + 8
            visible: shown
            radius: 10
            color: page.dark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(0, 0, 0, 0.05)
            onMatchesChanged: commandList.current = 0

            ListView {
                id: commandColumn

                anchors.fill: parent
                anchors.margins: 4
                implicitHeight: contentHeight
                clip: true
                model: commandList.matches
                currentIndex: commandList.current
                boundsBehavior: Flickable.StopAtBounds

                delegate: Rectangle {
                    id: command

                    required property var modelData
                    required property int index

                    width: ListView.view.width
                    height: 34
                    radius: 6
                    color: command.index === commandList.current ? SystemColors.controlAccent : "transparent"

                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        x: 8
                        width: parent.width - 16

                        Label {
                            width: parent.width
                            text: "/" + command.modelData.name + (command.modelData.hint ? "  " + command.modelData.hint : "")
                            elide: Text.ElideRight
                            font.pixelSize: 12
                            font.weight: Font.Medium
                            color: command.index === commandList.current ? "white" : SystemColors.label
                        }
                        Label {
                            width: parent.width
                            visible: text !== ""
                            text: command.modelData.description
                            elide: Text.ElideRight
                            font.pixelSize: 10
                            color: command.index === commandList.current ? Qt.rgba(1, 1, 1, 0.8) : SystemColors.secondaryLabel
                        }
                    }

                    TapHandler {
                        onTapped: {
                            commandList.current = command.index;
                            commandList.complete();
                        }
                    }
                }
            }
        }

        // The prompt, in macOS's filled style: its text, then the session's settings, the
        // context in use and Send (Stop during a turn) in a row inside it.
        Rectangle {
            id: composer

            Layout.fillWidth: true
            implicitHeight: composerColumn.implicitHeight + 12
            radius: 10
            color: page.dark ? Qt.rgba(1, 1, 1, prompt.activeFocus ? 0.11 : 0.07) : Qt.rgba(0, 0, 0, prompt.activeFocus ? 0.07 : 0.045)
            border.width: 1
            border.color: page.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06)

            ColumnLayout {
                id: composerColumn

                x: 6
                y: 6
                width: parent.width - 12
                spacing: 4

                Flickable {
                    id: promptScroll

                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(140, prompt.implicitHeight)
                    contentHeight: prompt.implicitHeight
                    contentWidth: width
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: OverlayScrollBar {}

                    T.TextArea {
                        id: prompt

                        width: promptScroll.width
                        leftPadding: 4
                        rightPadding: 4
                        topPadding: 2
                        bottomPadding: 2
                        enabled: page.chat.state === "ready" || page.chat.state === "busy"
                        wrapMode: TextEdit.Wrap
                        font.pixelSize: 13
                        color: SystemColors.label
                        selectionColor: SystemColors.selectedTextBackground
                        selectedTextColor: SystemColors.label
                        placeholderText: enabled ? (page.chat.commands.length > 0 ? qsTr("Ask %1, or type / for commands").arg(page.chat.agentName) : qsTr("Ask %1").arg(page.chat.agentName)) : ""
                        placeholderTextColor: SystemColors.tertiaryLabel
                        onCursorRectangleChanged: {
                            if (cursorRectangle.y < promptScroll.contentY)
                                promptScroll.contentY = cursorRectangle.y;
                            else if (cursorRectangle.y + cursorRectangle.height > promptScroll.contentY + promptScroll.height)
                                promptScroll.contentY = cursorRectangle.y + cursorRectangle.height - promptScroll.height;
                        }
                        Keys.onPressed: event => {
                            if (!commandList.shown)
                                return;
                            if (event.key === Qt.Key_Down) {
                                commandList.current = (commandList.current + 1) % commandList.matches.length;
                            } else if (event.key === Qt.Key_Up) {
                                commandList.current = (commandList.current + commandList.matches.length - 1) % commandList.matches.length;
                            } else if (event.key === Qt.Key_Tab || event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                                commandList.complete();
                            } else if (event.key === Qt.Key_Escape) {
                                commandList.dismissedFor = prompt.text;
                            } else {
                                return;
                            }
                            event.accepted = true;
                        }
                        Keys.onReturnPressed: event => {
                            if (event.modifiers & Qt.ShiftModifier) {
                                event.accepted = false;
                            } else if (page.chat.state === "ready") {
                                page.send();
                            }
                        }

                        PlaceholderText {
                            x: prompt.leftPadding
                            y: prompt.topPadding
                            width: prompt.width - prompt.leftPadding - prompt.rightPadding
                            text: prompt.placeholderText
                            font: prompt.font
                            color: prompt.placeholderTextColor
                            elide: Text.ElideRight
                            visible: !prompt.length && !prompt.preeditText
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 2

                    Repeater {
                        model: page.chat.options

                        delegate: T.AbstractButton {
                            id: optionButton

                            required property var modelData

                            Layout.maximumWidth: 140
                            implicitWidth: optionRow.implicitWidth + 12
                            implicitHeight: 22
                            hoverEnabled: true
                            onClicked: {
                                optionMenu.option = optionButton.modelData;
                                optionMenu.active = true;
                            }

                            background: Rectangle {
                                radius: 6
                                color: optionButton.hovered ? Qt.alpha(SystemColors.label, optionButton.down ? 0.14 : 0.08) : "transparent"
                            }
                            contentItem: Item {
                                RowLayout {
                                    id: optionRow

                                    anchors.centerIn: parent
                                    width: Math.min(implicitWidth, parent.width)
                                    spacing: 3

                                    Label {
                                        Layout.fillWidth: true
                                        text: optionButton.modelData.currentName
                                        elide: Text.ElideRight
                                        font.pixelSize: 11
                                        color: SystemColors.secondaryLabel
                                    }
                                    IconImage {
                                        name: "chevron.up.chevron.down"
                                        sourceSize.width: 8
                                        sourceSize.height: 8
                                        color: SystemColors.secondaryLabel
                                    }
                                }
                            }

                            HelpTag {
                                text: optionButton.modelData.description || optionButton.modelData.name
                            }
                        }
                    }
                    Item {
                        Layout.fillWidth: true
                    }
                    Label {
                        visible: text !== ""
                        text: page.chat.usage
                        font.pixelSize: 10
                        color: SystemColors.tertiaryLabel

                        HelpTag {
                            text: qsTr("Context in use, and the session's cost")
                        }
                    }
                    T.AbstractButton {
                        id: sendButton

                        readonly property bool stopping: page.chat.state === "busy"

                        Layout.leftMargin: 4
                        implicitWidth: 22
                        implicitHeight: 22
                        enabled: stopping || (page.chat.state === "ready" && prompt.text.trim() !== "")
                        onClicked: sendButton.stopping ? page.chat.cancel() : page.send()

                        background: Rectangle {
                            radius: width / 2
                            color: sendButton.enabled ? SystemColors.controlAccent : Qt.alpha(SystemColors.label, 0.15)
                            opacity: sendButton.down ? 0.8 : 1
                        }
                        contentItem: Item {
                            IconImage {
                                anchors.centerIn: parent
                                name: sendButton.stopping ? "stop.fill" : "arrow.up"
                                sourceSize.width: sendButton.stopping ? 9 : 11
                                sourceSize.height: sendButton.stopping ? 9 : 11
                                color: sendButton.enabled ? "white" : SystemColors.tertiaryLabel
                            }
                        }

                        HelpTag {
                            text: sendButton.stopping ? qsTr("Stop") : qsTr("Send (Return)")
                        }
                    }
                }
            }
        }
    }

    // A session's setting's values, made when its button is clicked, gone when closed.
    Loader {
        id: optionMenu

        property var option: ({})

        active: false
        sourceComponent: Menu {
            id: valuesMenu

            popupType: Popup.Native

            Component.onCompleted: Qt.callLater(valuesMenu.popup)
            onClosed: Qt.callLater(() => optionMenu.active = false)

            Instantiator {
                model: optionMenu.option.options ?? []

                delegate: MenuItem {
                    required property var modelData

                    text: modelData.name
                    checkable: true
                    checked: modelData.value === optionMenu.option.currentValue
                    onTriggered: page.chat.setOption(optionMenu.option.id, modelData.value)
                }

                onObjectAdded: (index, object) => valuesMenu.insertItem(index, object)
                onObjectRemoved: (index, object) => valuesMenu.removeItem(object)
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
