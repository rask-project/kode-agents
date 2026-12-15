pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Templates as T

import Kode.Sdk
import Rask.Controls
import Rask.Platform

import KodePlugins.Agents

// A session's conversation, a tab of the Agent page (docs/AGENTS.md, stage
// A2): the agent's messages (Markdown, through the Markdown plugin's
// MarkdownView), thoughts, tool calls and plan as they stream, its permission
// requests as buttons, the prompt (Return sends, ⇧Return a new line, / its
// commands) with the session's settings and Stop.
Item {
    id: conversation

    required property Chat chat
    // Ask Agent (A12): the composer to be focused, once it takes text.
    property bool focusAsked

    signal focusTaken

    function takeFocus() {
        if (!conversation.focusAsked || !prompt.enabled)
            return;
        prompt.forceActiveFocus();
        conversation.focusTaken();
    }

    // Later: focusTaken() clears the binding's source while it is still being updated.
    onFocusAskedChanged: Qt.callLater(conversation.takeFocus)
    Component.onCompleted: takeFocus()

    readonly property bool dark: Application.styleHints.colorScheme === Qt.ColorScheme.Dark

    // In view in an active window: a turn's end is told only otherwise (A14); not once the page goes.
    Binding {
        target: conversation.chat
        property: "watched"
        value: conversation.visible && conversation.Window.active
    }
    // A closed tab's chat may be gone first.
    Component.onDestruction: {
        if (conversation.chat)
            conversation.chat.watched = false;
    }
    // The Markdown plugin's view (this one's dependency); plain text without it. Parented:
    // the JavaScript engine collects a component it owns, leaving the agent's messages blank.
    readonly property Component markdownView: Qt.createComponent("KodePlugins.Markdown", "MarkdownView", Component.PreferSynchronous, conversation)

    component PlainView: TextEdit {
        id: plain

        property string markdown
        // As MarkdownView's: a find's matches marked, markedY() where the first one is.
        property string marked
        property bool markedCaseSensitive
        property bool markedRegularExpression
        property bool markedCurrent

        function markedY(): real {
            return plainMarks.first >= 0 ? plain.positionToRectangle(plainMarks.first).y : -1;
        }

        readonly property TextMarks marks: TextMarks {
            id: plainMarks

            document: plain.textDocument
            text: plain.marked
            caseSensitive: plain.markedCaseSensitive
            regularExpression: plain.markedRegularExpression
            current: plain.markedCurrent
            color: SystemColors.findHighlight
        }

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

    // A session setting's icon by its category (the ACP's); empty: none, its name is shown.
    function symbolOfCategory(category: string): string {
        switch (category) {
        case "model":
            return "cpu";
        case "mode":
            return "slider.horizontal.3";
        case "thought_level":
            return "brain";
        case "speed":
            return "hare";
        case "model_config":
            return "gearshape";
        default:
            return "";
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
        conversation.chat.send(prompt.text);
        prompt.clear();
    }

    // A sent prompt back into the composer, to edit and send again.
    function editSent(text: string) {
        prompt.text = text;
        prompt.forceActiveFocus();
        prompt.selectAll();
    }

    // Find (A14, the page's magnifying glass): in the conversation, its matches marked; the row
    // shown opened and scrolled to. No shortcut: ⌘F stays the editor's.
    property bool finding: false
    readonly property string findText: conversation.finding ? findBar.text : ""

    function showFind() {
        conversation.finding = true;
        findBar.focusFind();
    }

    function hideFind() {
        conversation.finding = false;
        conversation.takeFocus();
    }

    // A found row's mark (`markY` in it, -1: its top) a third of the way down.
    function reveal(row: Item, markY: real) {
        const top = row.y + Math.max(0, markY) - messages.height / 3;
        messages.contentY = Math.max(messages.originY - messages.topMargin, Math.min(top, messages.originY + messages.contentHeight + messages.bottomMargin - messages.height));
    }

    Connections {
        function onFoundChanged() {
            const row = conversation.chat.transcript.foundRow;
            if (row < 0)
                return;
            messages.following = false;
            messages.positionViewAtIndex(row, ListView.Center);
        }

        target: conversation.chat.transcript
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: 4
        spacing: 6

        // Why the session did not open, or why it asks to sign in.
        Label {
            Layout.fillWidth: true
            visible: conversation.chat.state === "failed" || conversation.chat.state === "authenticate"
            wrapMode: Text.Wrap
            font.pixelSize: 11
            color: conversation.chat.state === "failed" ? "#e5534b" : SystemColors.secondaryLabel
            text: conversation.chat.error
        }

        // The agent asks to sign in: its ways.
        Flow {
            Layout.fillWidth: true
            visible: conversation.chat.state === "authenticate"
            spacing: 6

            Repeater {
                model: conversation.chat.authMethods

                delegate: Button {
                    required property var modelData

                    text: modelData.terminal ? qsTr("%1 in a Terminal…").arg(modelData.name) : modelData.name
                    onClicked: conversation.chat.authenticate(modelData.id)

                    HelpTag {
                        text: parent.modelData.description ?? ""
                    }
                }
            }
        }

        // Signing in in Terminal: Continue once it is done.
        RowLayout {
            Layout.fillWidth: true
            visible: conversation.chat.state === "signingIn"
            spacing: 6

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.pixelSize: 11
                color: SystemColors.secondaryLabel
                text: qsTr("Sign in in the terminal, then press Continue.")
            }
            Button {
                text: qsTr("Cancel")
                onClicked: conversation.chat.cancelSignIn()
            }
            Button {
                text: qsTr("Continue")
                highlighted: true
                onClicked: conversation.chat.continueSignIn()
            }
        }

        SearchBar {
            id: findBar

            Layout.fillWidth: true
            visible: conversation.finding
            matchCount: conversation.chat.transcript.found.length
            currentMatch: conversation.chat.transcript.foundCurrent
            error: conversation.chat.transcript.findError
            onNext: conversation.chat.transcript.findNext()
            onPrevious: conversation.chat.transcript.findPrevious()
            onDone: conversation.hideFind()
            // The search follows the bar: its text and options.
            onTextChanged: findBar.search()
            onCaseSensitiveChanged: findBar.search()
            onRegularExpressionChanged: findBar.search()
            onVisibleChanged: findBar.search()

            function search() {
                conversation.chat.transcript.find(conversation.findText, findBar.caseSensitive, findBar.regularExpression);
            }
        }

        ListView {
            id: messages

            // An elicitation of the opening's request (A7) shows before the session does.
            visible: conversation.chat.state !== "starting" || messages.count > 0
            property bool following: true

            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            // Room for the frame of the row a find shows.
            leftMargin: 4
            topMargin: 4
            bottomMargin: 4
            spacing: 10
            model: conversation.chat.transcript
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: OverlayScrollBar {}
            onMovementEnded: messages.following = messages.atYEnd
            onContentHeightChanged: {
                if (messages.following)
                    Qt.callLater(messages.positionViewAtEnd);
            }

            delegate: rowDelegate
        }

        // While the agent works: a loader below the last message, so it is told
        // it is processing without watching the Stop button.
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            visible: conversation.chat.state === "busy"

            BusyIndicator {
                implicitWidth: 16
                implicitHeight: 16
                running: visible
            }
            Label {
                text: qsTr("The agent is working…")
                font.pixelSize: 11
                color: SystemColors.secondaryLabel
            }
        }

        // The agent's commands while a /name is typed: ↑↓ choose, Tab or Return complete.
        Rectangle {
            id: commandList

            property int current: 0
            property string dismissedFor
            readonly property var matches: prompt.activeFocus && prompt.text !== commandList.dismissedFor ? conversation.chat.commandsMatching(prompt.text) : []
            readonly property bool shown: matches.length > 0 && composer.visible

            function complete() {
                prompt.text = "/" + commandList.matches[commandList.current].name + " ";
                prompt.cursorPosition = prompt.length;
            }

            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(commandColumn.implicitHeight, 280) + 8
            visible: shown
            radius: 10
            color: conversation.dark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(0, 0, 0, 0.05)
            onMatchesChanged: commandList.current = 0

            ListView {
                id: commandColumn

                anchors.fill: parent
                anchors.margins: 4
                implicitHeight: contentHeight
                clip: true
                model: commandList.matches
                currentIndex: commandList.current
                spacing: 2
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: OverlayScrollBar {}
                // The one chosen with ↑↓ kept in view.
                onCurrentIndexChanged: commandColumn.positionViewAtIndex(commandColumn.currentIndex, ListView.Contain)

                delegate: Rectangle {
                    id: command

                    required property var modelData
                    required property int index

                    readonly property bool chosen: command.index === commandList.current

                    width: ListView.view.width
                    height: commandText.implicitHeight + 12
                    radius: 6
                    color: command.chosen ? SystemColors.controlAccent : "transparent"

                    Column {
                        id: commandText

                        anchors.verticalCenter: parent.verticalCenter
                        x: 8
                        width: parent.width - 16
                        spacing: 2

                        RowLayout {
                            width: parent.width
                            spacing: 6

                            Label {
                                text: "/" + command.modelData.name
                                textFormat: Text.PlainText
                                font.pixelSize: 12
                                font.weight: Font.Medium
                                color: command.chosen ? "white" : SystemColors.label
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: text !== ""
                                text: command.modelData.hint
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                font.pixelSize: 11
                                color: command.chosen ? Qt.rgba(1, 1, 1, 0.7) : SystemColors.tertiaryLabel
                            }
                        }
                        // The description's first line: some run to paragraphs.
                        Label {
                            width: parent.width
                            visible: text !== ""
                            text: command.modelData.description.split("\n")[0]
                            textFormat: Text.PlainText
                            maximumLineCount: 1
                            elide: Text.ElideRight
                            font.pixelSize: 11
                            color: command.chosen ? Qt.rgba(1, 1, 1, 0.85) : SystemColors.secondaryLabel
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

        // The folder's files while an @name is typed: ↑↓ choose, Tab or Return attach it.
        Rectangle {
            id: mentionList

            property int current: 0
            // Where the `@` is; -1: none being typed.
            property int start: -1
            readonly property var matches: conversation.chat.mentions
            readonly property bool shown: start >= 0 && matches.length > 0 && composer.visible && prompt.activeFocus

            function find() {
                const before = prompt.text.slice(0, prompt.cursorPosition);
                const typed = before.match(/(^|\s)@([^\s@]*)$/);
                mentionList.start = typed ? before.length - typed[2].length - 1 : -1;
                conversation.chat.findMentions(typed ? typed[2] : "");
            }

            function dismiss() {
                mentionList.start = -1;
                conversation.chat.findMentions("");
            }

            // The `@name` taken out of the text, the file attached.
            function complete() {
                const url = mentionList.matches[mentionList.current].url;
                const at = mentionList.start;
                prompt.remove(at, prompt.cursorPosition);
                conversation.chat.mention(url);
            }

            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(mentionColumn.implicitHeight, 280) + 8
            visible: shown
            radius: 10
            color: conversation.dark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(0, 0, 0, 0.05)
            onMatchesChanged: mentionList.current = 0

            ListView {
                id: mentionColumn

                anchors.fill: parent
                anchors.margins: 4
                implicitHeight: contentHeight
                clip: true
                model: mentionList.matches
                currentIndex: mentionList.current
                spacing: 2
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: OverlayScrollBar {}
                onCurrentIndexChanged: mentionColumn.positionViewAtIndex(mentionColumn.currentIndex, ListView.Contain)

                delegate: Rectangle {
                    id: mention

                    required property var modelData
                    required property int index

                    readonly property bool chosen: mention.index === mentionList.current

                    width: ListView.view.width
                    height: mentionRow.implicitHeight + 10
                    radius: 6
                    color: mention.chosen ? SystemColors.controlAccent : "transparent"

                    RowLayout {
                        id: mentionRow

                        anchors.verticalCenter: parent.verticalCenter
                        x: 8
                        width: parent.width - 16
                        spacing: 6

                        Label {
                            text: mention.modelData.name
                            textFormat: Text.PlainText
                            font.pixelSize: 12
                            font.weight: Font.Medium
                            color: mention.chosen ? "white" : SystemColors.label
                        }
                        Label {
                            Layout.fillWidth: true
                            text: mention.modelData.path
                            textFormat: Text.PlainText
                            elide: Text.ElideMiddle
                            font.pixelSize: 11
                            color: mention.chosen ? Qt.rgba(1, 1, 1, 0.7) : SystemColors.tertiaryLabel
                        }
                    }

                    TapHandler {
                        onTapped: {
                            mentionList.current = mention.index;
                            mentionList.complete();
                        }
                    }
                }
            }
        }

        // Prompts sent during a turn, waiting for it to end (A14): each editable, × takes it out,
        // ↑ sends it once no turn runs (after a Stop).
        ColumnLayout {
            Layout.fillWidth: true
            visible: composer.visible && conversation.chat.queued.length > 0
            spacing: 4

            Repeater {
                model: conversation.chat.queued

                delegate: Rectangle {
                    id: queuedPrompt

                    required property string modelData
                    required property int index

                    Layout.fillWidth: true
                    implicitHeight: queuedRow.implicitHeight + 8
                    radius: 8
                    color: Qt.alpha(SystemColors.label, 0.05)
                    border.width: 1
                    border.color: Qt.alpha(SystemColors.label, 0.08)

                    RowLayout {
                        id: queuedRow

                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 4
                        spacing: 4

                        IconImage {
                            name: "clock"
                            sourceSize.width: 11
                            sourceSize.height: 11
                            color: SystemColors.secondaryLabel

                            HelpTag {
                                text: qsTr("Sent when the turn ends")
                            }
                        }
                        T.TextField {
                            id: queuedText

                            Layout.fillWidth: true
                            implicitHeight: contentHeight + topPadding + bottomPadding
                            topPadding: 2
                            bottomPadding: 2
                            text: queuedPrompt.modelData
                            font.pixelSize: 12
                            color: SystemColors.label
                            selectionColor: SystemColors.selectedTextBackground
                            selectedTextColor: SystemColors.label
                            onEditingFinished: conversation.chat.editQueued(queuedPrompt.index, queuedText.text)
                        }
                        BarButton {
                            visible: conversation.chat.state === "ready"
                            icon.name: "arrow.up.circle"
                            onClicked: conversation.chat.sendQueued(queuedPrompt.index)

                            HelpTag {
                                text: qsTr("Send now")
                            }
                        }
                        BarButton {
                            icon.name: "xmark"
                            onClicked: conversation.chat.editQueued(queuedPrompt.index, "")

                            HelpTag {
                                text: qsTr("Remove")
                            }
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
            visible: conversation.chat.state === "ready" || conversation.chat.state === "busy"
            implicitHeight: composerColumn.implicitHeight + 12
            radius: 10
            color: conversation.dark ? Qt.rgba(1, 1, 1, prompt.activeFocus ? 0.11 : 0.07) : Qt.rgba(0, 0, 0, prompt.activeFocus ? 0.07 : 0.045)
            border.width: drop.containsDrag ? 2 : 1
            border.color: drop.containsDrag ? SystemColors.controlAccent : conversation.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.06)

            ColumnLayout {
                id: composerColumn

                x: 6
                y: 6
                width: parent.width - 12
                spacing: 4

                // What the next prompt sends along; × leaves one out.
                Flow {
                    Layout.fillWidth: true
                    visible: conversation.chat.attachments.length > 0
                    spacing: 4

                    Repeater {
                        model: conversation.chat.attachments

                        delegate: Rectangle {
                            id: chip

                            required property string modelData
                            required property int index

                            readonly property bool inView: chip.index === 0 && (conversation.chat?.viewAttached ?? false)

                            // Its images as a stack (a video's frames, one behind the other); none: an icon.
                            readonly property var stack: conversation.chat?.attachmentStacks[chip.index] ?? null
                            readonly property bool pictured: chip.stack !== null && chip.stack.count > 0

                            width: Math.min(chipRow.implicitWidth + 12, composerColumn.width)
                            height: chip.pictured ? frames.implicitHeight + 12 : 20
                            radius: 5
                            color: Qt.alpha(SystemColors.label, 0.08)

                            HelpTag {
                                text: chip.inView ? qsTr("The document in view: the agent is told of it and reads it if it needs to") : chip.modelData
                            }

                            RowLayout {
                                id: chipRow

                                anchors.fill: parent
                                anchors.leftMargin: 6
                                anchors.rightMargin: 4
                                spacing: 4

                                IconImage {
                                    visible: !chip.pictured
                                    name: conversation.chat?.attachmentIcons[chip.index] ?? "doc.text"
                                    sourceSize.width: 10
                                    sourceSize.height: 10
                                    color: SystemColors.secondaryLabel
                                }
                                FrameStack {
                                    id: frames

                                    visible: chip.pictured
                                    Layout.preferredWidth: frames.implicitWidth
                                    Layout.preferredHeight: frames.implicitHeight
                                    thumbnails: chip.stack?.thumbnails ?? []
                                    count: chip.stack?.count ?? 0
                                    edge: 32
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: chip.modelData
                                    textFormat: Text.PlainText
                                    elide: Text.ElideMiddle
                                    font.pixelSize: 11
                                }
                                T.AbstractButton {
                                    id: unattach

                                    implicitWidth: 14
                                    implicitHeight: 14
                                    hoverEnabled: true
                                    onClicked: conversation.chat.removeAttachment(chip.index)

                                    background: Rectangle {
                                        radius: 3
                                        color: unattach.hovered ? Qt.alpha(SystemColors.label, 0.14) : "transparent"
                                    }
                                    contentItem: CloseMark {
                                        length: 7
                                    }
                                }
                            }
                        }
                    }
                }

                // Images and audio being read, and why one was not attached.
                RowLayout {
                    Layout.fillWidth: true
                    visible: conversation.chat.preparing > 0 || conversation.chat.attachmentError !== ""
                    spacing: 4

                    BusyIndicator {
                        visible: conversation.chat.preparing > 0
                        running: visible
                        Layout.preferredWidth: 14
                        Layout.preferredHeight: 14
                    }
                    Label {
                        Layout.fillWidth: true
                        text: conversation.chat.preparing > 0 ? qsTr("Preparing…") : conversation.chat.attachmentError
                        wrapMode: Text.Wrap
                        font.pixelSize: 11
                        color: SystemColors.secondaryLabel
                    }
                }

                Flickable {
                    id: promptScroll

                    Layout.fillWidth: true
                    // Grows with the text up to 8 lines, then scrolls (the TextArea keeps the caret in view).
                    Layout.preferredHeight: Math.min(prompt.implicitHeight, Math.ceil(8 * fontMetrics.lineSpacing) + prompt.topPadding + prompt.bottomPadding)
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    ScrollBar.vertical: OverlayScrollBar {}

                    FontMetrics {
                        id: fontMetrics

                        font: prompt.font
                    }

                    TextArea.flickable: T.TextArea {
                        id: prompt

                        // The template leaves its size to a style.
                        implicitHeight: contentHeight + topPadding + bottomPadding
                        leftPadding: 4
                        rightPadding: 4
                        topPadding: 4
                        bottomPadding: 4
                        enabled: conversation.chat.state === "ready" || conversation.chat.state === "busy"
                        onEnabledChanged: conversation.takeFocus()
                        // `@` (A12): the files matching what follows it, while the caret is there.
                        onTextChanged: mentionList.find()
                        onCursorPositionChanged: mentionList.find()
                        wrapMode: TextEdit.Wrap
                        font.pixelSize: 13
                        color: SystemColors.label
                        selectionColor: SystemColors.selectedTextBackground
                        selectedTextColor: SystemColors.label
                        placeholderText: enabled ? (conversation.chat.commands.length > 0 ? qsTr("Ask %1, @ for files, / for commands").arg(conversation.chat.agentName) : qsTr("Ask %1, @ for files").arg(conversation.chat.agentName)) : ""
                        placeholderTextColor: SystemColors.tertiaryLabel
                        Keys.onPressed: event => {
                            if (event.matches(StandardKey.Paste) && conversation.chat.pasteMedia()) {
                                event.accepted = true;
                                return;
                            }
                            if (mentionList.shown) {
                                if (event.key === Qt.Key_Down) {
                                    mentionList.current = (mentionList.current + 1) % mentionList.matches.length;
                                } else if (event.key === Qt.Key_Up) {
                                    mentionList.current = (mentionList.current + mentionList.matches.length - 1) % mentionList.matches.length;
                                } else if (event.key === Qt.Key_Tab || event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                                    mentionList.complete();
                                } else if (event.key === Qt.Key_Escape) {
                                    mentionList.dismiss();
                                } else {
                                    return;
                                }
                                event.accepted = true;
                                return;
                            }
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
                            } else if (conversation.chat.state === "ready" || conversation.chat.state === "busy") {
                                // During a turn: queued.
                                conversation.send();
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
                    spacing: 4

                    T.AbstractButton {
                        id: attachButton

                        Layout.alignment: Qt.AlignBottom
                        implicitWidth: 26
                        implicitHeight: 26
                        hoverEnabled: true
                        onClicked: attachMenu.active = true

                        background: Rectangle {
                            radius: 6
                            color: attachButton.hovered ? Qt.alpha(SystemColors.label, attachButton.down ? 0.14 : 0.08) : "transparent"
                        }
                        contentItem: Item {
                            IconImage {
                                anchors.centerIn: parent
                                name: "paperclip"
                                sourceSize.width: 15
                                sourceSize.height: 15
                                color: SystemColors.label
                            }
                        }

                        HelpTag {
                            text: qsTr("Send the document in view, its selection or its problems along")
                        }
                    }

                    // The settings, wrapped as the panel narrows; then the context in use.
                    Flow {
                        Layout.fillWidth: true
                        Layout.alignment: Qt.AlignBottom
                        spacing: 2

                        Repeater {
                            model: conversation.chat.options

                            delegate: T.AbstractButton {
                                id: optionButton

                                required property var modelData

                                // An icon for the categories the ACP names; the rest say their name.
                                readonly property string symbol: conversation.symbolOfCategory(modelData.category)

                                width: Math.min(optionRow.implicitWidth + 14, 220)
                                implicitHeight: 26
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
                                        spacing: 4

                                        IconImage {
                                            visible: optionButton.symbol !== ""
                                            name: optionButton.symbol
                                            sourceSize.width: 13
                                            sourceSize.height: 13
                                            color: SystemColors.secondaryLabel
                                        }
                                        Label {
                                            Layout.fillWidth: true
                                            text: optionButton.symbol !== "" ? optionButton.modelData.currentName : qsTr("%1: %2").arg(optionButton.modelData.name).arg(optionButton.modelData.currentName)
                                            elide: Text.ElideRight
                                            font.pixelSize: 13
                                            color: SystemColors.secondaryLabel
                                        }
                                        IconImage {
                                            name: "chevron.up.chevron.down"
                                            sourceSize.width: 10
                                            sourceSize.height: 10
                                            color: SystemColors.secondaryLabel
                                        }
                                    }
                                }

                                HelpTag {
                                    text: optionButton.modelData.description ? qsTr("%1: %2").arg(optionButton.modelData.name).arg(optionButton.modelData.description) : optionButton.modelData.name
                                }
                            }
                        }
                        Label {
                            height: 26
                            leftPadding: 4
                            verticalAlignment: Text.AlignVCenter
                            visible: text !== ""
                            text: conversation.chat.usage
                            font.pixelSize: 10
                            color: SystemColors.tertiaryLabel

                            HelpTag {
                                text: qsTr("Context in use, and the session's cost")
                            }
                        }
                    }
                    T.AbstractButton {
                        id: sendButton

                        // During a turn with nothing typed; with a prompt typed, it queues it.
                        readonly property bool stopping: conversation.chat.state === "busy" && prompt.text.trim() === ""

                        Layout.alignment: Qt.AlignBottom
                        implicitWidth: 26
                        implicitHeight: 26
                        enabled: stopping || ((conversation.chat.state === "ready" || conversation.chat.state === "busy") && prompt.text.trim() !== "" && conversation.chat.preparing === 0)
                        onClicked: sendButton.stopping ? conversation.chat.cancel() : conversation.send()

                        background: Rectangle {
                            radius: width / 2
                            color: sendButton.enabled ? SystemColors.controlAccent : Qt.alpha(SystemColors.label, 0.15)
                            opacity: sendButton.down ? 0.8 : 1
                        }
                        contentItem: Item {
                            IconImage {
                                anchors.centerIn: parent
                                name: sendButton.stopping ? "stop.fill" : "arrow.up"
                                sourceSize.width: sendButton.stopping ? 10 : 13
                                sourceSize.height: sendButton.stopping ? 10 : 13
                                color: sendButton.enabled ? "white" : SystemColors.secondaryLabel
                            }
                        }

                        HelpTag {
                            text: sendButton.stopping ? qsTr("Stop") : conversation.chat.state === "busy" ? qsTr("Send when the turn ends (Return)") : qsTr("Send (Return)")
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

            // The setting's name, as a title.
            MenuItem {
                text: optionMenu.option.name ?? ""
                enabled: false
            }
            MenuSeparator {}
            Instantiator {
                model: optionMenu.option.options ?? []

                delegate: MenuItem {
                    required property var modelData

                    text: modelData.name
                    checkable: true
                    checked: modelData.value === optionMenu.option.currentValue
                    onTriggered: conversation.chat.setOption(optionMenu.option.id, modelData.value)
                }

                onObjectAdded: (index, object) => valuesMenu.insertItem(index + 2, object)
                onObjectRemoved: (index, object) => valuesMenu.removeItem(object)
            }
        }
    }

    Loader {
        id: attachMenu

        active: false
        sourceComponent: Menu {
            id: contextMenu

            readonly property var view: Workspace.activeView

            popupType: Popup.Native

            Component.onCompleted: Qt.callLater(contextMenu.popup)
            onClosed: Qt.callLater(() => attachMenu.active = false)

            MenuItem {
                text: Workspace.activeDocument ? qsTr("Document “%1”").arg(Workspace.activeDocument.name) : qsTr("Document")
                enabled: Workspace.activeDocument !== null
                onTriggered: conversation.chat.attach("document")
            }
            MenuItem {
                text: qsTr("Selection")
                enabled: Workspace.activeDocument !== null && contextMenu.view !== null && contextMenu.view.selectionEnd > contextMenu.view.selectionStart
                onTriggered: conversation.chat.attach("selection")
            }
            MenuItem {
                text: qsTr("Problems")
                enabled: Workspace.activeDocument !== null
                onTriggered: conversation.chat.attach("problems")
            }
            MenuSeparator {}
            MenuItem {
                text: conversation.chat.takesImages ? qsTr("Image…") : qsTr("Image… (%1 does not take images)").arg(conversation.chat.agentName)
                enabled: conversation.chat.takesImages
                onTriggered: mediaDialog.open(qsTr("Choose Images"), [qsTr("Images (*.png *.jpg *.jpeg *.gif *.webp *.heic *.tiff *.bmp)")])
            }
            MenuItem {
                // A link to the file, its frames too where the agent takes images.
                text: qsTr("Video…")
                onTriggered: mediaDialog.open(qsTr("Choose Videos"), [qsTr("Videos (*.mov *.mp4 *.m4v)")])
            }
            MenuItem {
                text: conversation.chat.takesAudio ? qsTr("Audio…") : qsTr("Audio… (%1 does not take audio)").arg(conversation.chat.agentName)
                enabled: conversation.chat.takesAudio
                onTriggered: mediaDialog.open(qsTr("Choose Audio Files"), [qsTr("Audio (*.wav *.mp3 *.m4a *.aac *.flac *.ogg *.aiff)")])
            }
        }
    }

    // Export (A14, the page's button): the conversation as Markdown, in a new document or a file.
    function showExport() {
        exportMenu.active = true;
    }

    Loader {
        id: exportMenu

        active: false
        sourceComponent: Menu {
            id: exportChoices

            popupType: Popup.Native

            Component.onCompleted: Qt.callLater(exportChoices.popup)
            onClosed: Qt.callLater(() => exportMenu.active = false)

            MenuItem {
                text: qsTr("Open as New Document")
                onTriggered: Workspace.openNew(conversation.chat.markdown(), "Markdown")
            }
            MenuItem {
                text: qsTr("Save as Markdown…")
                onTriggered: exportDialog.active = true
            }
        }
    }

    Loader {
        id: exportDialog

        active: false
        sourceComponent: FileDialog {
            title: qsTr("Export Conversation")
            fileMode: FileDialog.SaveFile
            defaultSuffix: "md"
            nameFilters: [qsTr("Markdown (*.md)")]
            currentFolder: Workspace.folder
            selectedFile: Workspace.folder.toString() + "/" + (conversation.chat.title || qsTr("Conversation")).replace(/[\/:]/g, "-") + ".md"
            onAccepted: {
                Files.writeText(selectedFile, conversation.chat.markdown(), error => {
                    if (error)
                        conversation.chat.exportFailed(error);
                });
                exportDialog.active = false;
            }
            onRejected: exportDialog.active = false
            Component.onCompleted: open()
        }
    }

    // The paperclip's Image… and Audio…, made when chosen.
    Loader {
        id: mediaDialog

        property string title
        property var filters: []

        function open(title: string, filters: var) {
            mediaDialog.title = title;
            mediaDialog.filters = filters;
            mediaDialog.active = true;
        }

        active: false
        sourceComponent: FileDialog {
            title: mediaDialog.title
            nameFilters: mediaDialog.filters
            fileMode: FileDialog.OpenFiles
            onAccepted: {
                conversation.chat.attachFiles(selectedFiles);
                mediaDialog.active = false;
            }
            onRejected: mediaDialog.active = false
            Component.onCompleted: open()
        }
    }

    // Images, audio files and videos (as frames) dropped anywhere on the conversation (A8): the
    // composer's border shows it.
    DropArea {
        id: drop

        anchors.fill: parent
        keys: ["text/uri-list"]
        onDropped: drop => {
            conversation.chat.attachFiles(drop.urls);
            drop.acceptProposedAction();
        }
    }

    // A row of a conversation: the main one's, or a subagent's nested under its card (A10).
    Component {
        id: rowDelegate

        Item {
            id: row

            required property int index
            required property string kind
            required property string text
            required property string title
            required property string status
            required property string toolKind
            required property string detail
            required property var entries
            required property bool reviewable
            required property var values
            required property string error
            required property string session
            required property var locations

            // In a subagent's conversation, nested under its card: what acts on the main one's
            // rows by index (Review) is left out.
            readonly property bool nested: row.ListView.view.objectName === "nested"

            property bool open: false
            // The row ⌘F shows: opened, its first mark scrolled to.
            readonly property bool shownFound: !row.nested && conversation.chat.transcript.foundRow === row.index

            function showFound() {
                if (!row.shownFound)
                    return;
                row.open = true;
                Qt.callLater(() => conversation.reveal(row, row.markedY()));
            }

            // Its text with marks: a PlainView or the Markdown plugin's view (another module, so
            // untyped), both with markedY().
            property var markedText: null

            // Where its text's first mark is, in the row; -1: none.
            function markedY(): real {
                const marked = row.markedText;
                const y = marked ? marked.markedY() : -1;
                return y >= 0 ? marked.mapToItem(row, 0, y).y : -1;
            }

            onShownFoundChanged: row.showFound()
            Component.onCompleted: row.showFound()

            width: ListView.view.width - ListView.view.leftMargin - 6
            implicitHeight: view.implicitHeight
            height: implicitHeight

            // The row a find shows, behind its text.
            Rectangle {
                anchors.fill: parent
                anchors.margins: -4
                visible: row.shownFound
                radius: 8
                color: Qt.alpha(SystemColors.findHighlight, 0.12)
                border.width: 1
                border.color: Qt.alpha(SystemColors.findHighlight, 0.6)
            }

            Loader {
                id: view

                width: parent.width
                sourceComponent: row.kind === "user" ? userView : row.kind === "agent" ? agentView : row.kind === "thought" ? thoughtView : row.kind === "tool" ? toolView : row.kind === "plan" ? planView : row.kind === "permission" ? permissionView : row.kind === "edit" ? editView : row.kind === "elicitation" ? elicitationView : row.kind === "compaction" ? compactionView : row.kind === "subagent" ? subagentView : row.kind === "message" ? messageView : row.kind === "stats" ? statsView : noticeView
            }

            Component {
                id: userView

                Rectangle {
                    id: userBubble

                    implicitHeight: userColumn.implicitHeight + 12
                    radius: 8
                    color: Qt.alpha(SystemColors.controlAccent, 0.18)

                    HoverHandler {
                        id: userHover
                    }

                    Column {
                        id: userColumn

                        x: 8
                        y: 6
                        width: parent.width - 16
                        spacing: 2

                        PlainView {
                            width: parent.width
                            markdown: row.text
                            Component.onCompleted: row.markedText = this
                            marked: conversation.findText
                            markedCaseSensitive: findBar.caseSensitive
                            markedRegularExpression: findBar.regularExpression
                            markedCurrent: row.shownFound
                        }
                        // The images it sent along: each as it is; a video's frames one behind the
                        // other, how many on top.
                        Flow {
                            width: parent.width
                            visible: row.kind === "user" && row.entries.length > 0
                            topPadding: 4
                            spacing: 8

                            Repeater {
                                model: row.kind === "user" ? row.entries : []

                                delegate: Item {
                                    id: sent

                                    required property var modelData

                                    readonly property bool stacked: sent.modelData.count > 1

                                    width: sent.stacked ? sentFrames.implicitWidth : sentImage.width
                                    height: sent.stacked ? sentFrames.implicitHeight : sentImage.height

                                    Image {
                                        id: sentImage

                                        visible: !sent.stacked
                                        width: Math.min(implicitWidth, 120)
                                        height: Math.min(implicitHeight, 120)
                                        source: sent.stacked ? "" : sent.modelData.thumbnails[0]
                                        fillMode: Image.PreserveAspectFit
                                        asynchronous: true
                                    }
                                    FrameStack {
                                        id: sentFrames

                                        visible: sent.stacked
                                        thumbnails: sent.stacked ? sent.modelData.thumbnails : []
                                        count: sent.modelData.count
                                        edge: 96
                                    }
                                }
                            }
                        }
                        // What it sent along.
                        Label {
                            width: parent.width
                            visible: row.detail !== ""
                            text: "📎 " + row.detail
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            font.pixelSize: 10
                            color: SystemColors.secondaryLabel
                        }
                    }

                    // The prompt back into the composer, to edit and send again; after the
                    // column, whose text view would take the click.
                    T.AbstractButton {
                        id: editPromptButton

                        visible: userHover.hovered && !row.nested
                        anchors.right: parent.right
                        anchors.top: parent.top
                        anchors.margins: 4
                        implicitWidth: 18
                        implicitHeight: 18
                        hoverEnabled: true
                        onClicked: conversation.editSent(row.text)

                        background: Rectangle {
                            radius: 4
                            color: Qt.alpha(SystemColors.label, editPromptButton.hovered ? 0.14 : 0.07)
                        }
                        contentItem: IconImage {
                            anchors.centerIn: parent
                            name: "square.and.pencil"
                            sourceSize.width: 11
                            sourceSize.height: 11
                            color: SystemColors.secondaryLabel
                        }

                        HelpTag {
                            text: qsTr("Edit and send again")
                        }
                    }
                }
            }

            Component {
                id: agentView

                Loader {
                    id: markdown

                    sourceComponent: conversation.markdownView.status === Component.Ready ? conversation.markdownView : plainView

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
                    Binding {
                        target: markdown.item
                        property: "marked"
                        value: conversation.findText
                    }
                    Binding {
                        target: row
                        property: "markedText"
                        value: markdown.item
                    }
                    Binding {
                        target: markdown.item
                        property: "markedCaseSensitive"
                        value: findBar.caseSensitive
                    }
                    Binding {
                        target: markdown.item
                        property: "markedRegularExpression"
                        value: findBar.regularExpression
                    }
                    Binding {
                        target: markdown.item
                        property: "markedCurrent"
                        value: row.shownFound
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
                            name: conversation.symbolOf(row.toolKind)
                            sourceSize.width: 13
                            sourceSize.height: 13
                            color: SystemColors.secondaryLabel
                            Layout.alignment: Qt.AlignTop
                        }
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: row.title
                            elide: Text.ElideRight
                            font.pixelSize: 12
                        }
                        IconImage {
                            name: conversation.statusSymbol(row.status)
                            sourceSize.width: 12
                            sourceSize.height: 12
                            color: row.status === "failed" ? "#e5534b" : row.status === "completed" ? "#57ab5a" : SystemColors.secondaryLabel
                            Layout.alignment: Qt.AlignTop
                        }
                        // The change in Kode's diff view.
                        T.AbstractButton {
                            id: toolReview

                            visible: row.reviewable && !row.nested
                            implicitWidth: toolReviewText.implicitWidth + 10
                            implicitHeight: 18
                            hoverEnabled: true
                            onClicked: conversation.chat.reviewChange(row.index)

                            background: Rectangle {
                                radius: 4
                                color: Qt.alpha(SystemColors.label, toolReview.hovered ? 0.14 : 0.07)
                            }
                            contentItem: Label {
                                id: toolReviewText

                                text: qsTr("Review")
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                                font.pixelSize: 10
                            }
                        }
                    }
                    // Its places, each opened in the editor at its line.
                    Flow {
                        Layout.fillWidth: true
                        Layout.leftMargin: 19
                        visible: row.locations.length > 0
                        spacing: 8

                        Repeater {
                            model: row.locations

                            delegate: Label {
                                id: place

                                required property var modelData

                                text: place.modelData.path.split("/").pop() + (place.modelData.line >= 0 ? ":" + (place.modelData.line + 1) : "")
                                font.pixelSize: 10
                                font.underline: placeHover.hovered
                                color: SystemColors.controlAccent

                                HoverHandler {
                                    id: placeHover

                                    cursorShape: Qt.PointingHandCursor
                                }
                                TapHandler {
                                    onTapped: conversation.chat.openLocation(place.modelData.path, place.modelData.line)
                                }
                                HelpTag {
                                    text: place.modelData.path
                                }
                            }
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.leftMargin: 19
                        visible: row.detail !== "" && (row.locations.length === 0 || row.detail !== row.locations[0].path)
                        // A command's last lines while closed; a tool's first ones.
                        text: row.open || row.toolKind !== "execute" ? row.detail : row.detail.split("\n").filter(line => line !== "").slice(-4).join("\n")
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
                    // A subagent it started: its conversation under it.
                    Loader {
                        Layout.fillWidth: true
                        Layout.leftMargin: 19
                        active: row.session !== ""
                        visible: active
                        sourceComponent: subagentConversation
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
                    // A plan in Markdown (plan_update).
                    PlainView {
                        Layout.fillWidth: true
                        visible: row.text !== ""
                        markdown: row.text
                        Component.onCompleted: row.markedText = this
                        marked: conversation.findText
                        markedCaseSensitive: findBar.caseSensitive
                        markedRegularExpression: findBar.regularExpression
                        markedCurrent: row.shownFound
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
                                name: conversation.statusSymbol(entry.modelData.status)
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

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Allow: %1?").arg(row.title)
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                            }
                            Label {
                                visible: row.detail !== ""
                                text: row.detail
                                font.family: "Menlo"
                                font.pixelSize: 10
                                color: SystemColors.secondaryLabel
                            }
                        }
                        Flow {
                            Layout.fillWidth: true
                            visible: row.status === "pending"
                            spacing: 6

                            Button {
                                visible: row.reviewable
                                text: qsTr("Review")
                                onClicked: conversation.chat.reviewChange(row.index)

                                HelpTag {
                                    text: qsTr("Show the change in Kode's diff view before allowing it")
                                }
                            }

                            Repeater {
                                model: row.entries

                                delegate: Button {
                                    required property var modelData

                                    text: modelData.name
                                    highlighted: modelData.kind === "allow_once"
                                    onClicked: conversation.chat.answerPermission(row.index, modelData.optionId, modelData.name)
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
                id: elicitationView

                ElicitationCard {
                    chat: conversation.chat
                    entry: row.index
                    message: row.text
                    title: row.title
                    status: row.status
                    url: row.detail
                    fields: row.entries
                    values: row.values
                    error: row.error
                }
            }

            Component {
                id: editView

                Rectangle {
                    implicitHeight: edit.implicitHeight + 16
                    radius: 8
                    color: "transparent"
                    border.width: 1
                    border.color: Qt.alpha(SystemColors.label, row.status === "pending" ? 0.2 : 0.1)

                    ColumnLayout {
                        id: edit

                        x: 8
                        y: 8
                        width: parent.width - 16
                        spacing: 6

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            IconImage {
                                name: "pencil.line"
                                sourceSize.width: 13
                                sourceSize.height: 13
                                color: SystemColors.secondaryLabel
                            }
                            Label {
                                Layout.fillWidth: true
                                text: row.title.split("/").pop()
                                elide: Text.ElideMiddle
                                font.pixelSize: 12
                                font.weight: Font.Medium

                                HelpTag {
                                    text: row.title
                                }
                            }
                            Label {
                                text: row.detail
                                font.family: "Menlo"
                                font.pixelSize: 10
                                color: SystemColors.secondaryLabel
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            visible: row.status === "pending"
                            spacing: 6

                            Button {
                                text: qsTr("Review")
                                onClicked: conversation.chat.reviewEdit(row.index)

                                HelpTag {
                                    text: qsTr("Accept or reject each change in Kode's diff view")
                                }
                            }
                            Item {
                                Layout.fillWidth: true
                            }
                            Button {
                                text: qsTr("Reject")
                                onClicked: conversation.chat.rejectEdit(row.index)
                            }
                            Button {
                                text: qsTr("Accept")
                                highlighted: true
                                onClicked: conversation.chat.acceptEdit(row.index)
                            }
                        }
                        Label {
                            visible: row.status !== "pending"
                            text: row.status === "accepted" ? qsTr("Accepted") : row.status === "rejected" ? qsTr("Rejected") : row.status === "partial" ? qsTr("Partly accepted") : qsTr("Cancelled")
                            font.pixelSize: 11
                            color: SystemColors.secondaryLabel
                        }
                    }
                }
            }

            Component {
                id: statsView

                // The turn's time and tokens; Undo Turn while its edits can be undone (A13).
                ColumnLayout {
                    spacing: 2

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        Item {
                            Layout.fillWidth: true
                        }
                        Button {
                            visible: row.status === "undoable" || row.status === "undoing"
                            enabled: row.status === "undoable"
                            text: qsTr("Undo Turn")
                            font.pixelSize: 11
                            onClicked: conversation.chat.undoTurn(row.index)

                            HelpTag {
                                text: qsTr("Put back the files this turn changed, those not changed since")
                            }
                        }
                        Label {
                            text: row.status === "undone" ? qsTr("Undone · %1").arg(row.text) : row.text
                            font.pixelSize: 10
                            font.features: {
                                "tnum": 1
                            }
                            color: SystemColors.tertiaryLabel
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: row.detail !== ""
                        text: row.detail
                        horizontalAlignment: Text.AlignRight
                        wrapMode: Text.Wrap
                        font.pixelSize: 10
                        color: SystemColors.secondaryLabel
                    }
                }
            }

            Component {
                id: noticeView

                // Kode's own (no severity), or the agent's notice in its severity's color.
                Label {
                    text: row.detail !== "" ? row.text + "\n" + row.detail : row.text
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    font.pixelSize: 11
                    color: row.status === "error" ? "#e5534b" : row.status === "warning" ? "#c69026" : SystemColors.secondaryLabel
                }
            }

            // The context compacted: a divider, its summary under it on a click.
            Component {
                id: compactionView

                ColumnLayout {
                    spacing: 4

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 1
                            color: Qt.alpha(SystemColors.label, 0.15)
                        }
                        Label {
                            text: row.status === "in_progress" ? qsTr("Compacting context…") : row.status === "completed" ? qsTr("Context compacted") : row.status === "failed" ? qsTr("Compaction failed") : qsTr("Compaction cancelled")
                            font.pixelSize: 11
                            color: row.status === "failed" ? "#e5534b" : SystemColors.secondaryLabel

                            TapHandler {
                                onTapped: row.open = !row.open
                            }
                        }
                        IconImage {
                            visible: row.detail !== ""
                            name: row.open ? "chevron.down" : "chevron.right"
                            sourceSize.width: 9
                            sourceSize.height: 9
                            color: SystemColors.secondaryLabel
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            implicitHeight: 1
                            color: Qt.alpha(SystemColors.label, 0.15)
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: row.text !== ""
                        text: row.text
                        wrapMode: Text.Wrap
                        horizontalAlignment: Text.AlignHCenter
                        font.pixelSize: 11
                        color: "#e5534b"
                    }
                    PlainView {
                        Layout.fillWidth: true
                        visible: row.open && row.detail !== ""
                        markdown: row.detail
                        Component.onCompleted: row.markedText = this
                        marked: conversation.findText
                        markedCaseSensitive: findBar.caseSensitive
                        markedRegularExpression: findBar.regularExpression
                        markedCurrent: row.shownFound
                        font.pixelSize: 11
                    }
                }
            }

            // A subagent the agent made: its title, state and task; its conversation under it.
            Component {
                id: subagentView

                Rectangle {
                    implicitHeight: subagent.implicitHeight + 12
                    radius: 8
                    color: "transparent"
                    border.width: 1
                    border.color: Qt.alpha(SystemColors.label, 0.15)

                    ColumnLayout {
                        id: subagent

                        x: 8
                        y: 6
                        width: parent.width - 16
                        spacing: 4

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6

                            IconImage {
                                name: "person.2"
                                sourceSize.width: 13
                                sourceSize.height: 13
                                color: SystemColors.secondaryLabel
                            }
                            Label {
                                Layout.fillWidth: true
                                text: row.title !== "" ? row.title : qsTr("Subagent")
                                elide: Text.ElideRight
                                font.pixelSize: 12
                                font.weight: Font.Medium
                            }
                            BusyIndicator {
                                visible: row.status === "running"
                                running: visible
                                implicitWidth: 12
                                implicitHeight: 12
                            }
                            Label {
                                visible: row.status !== "running"
                                text: row.status === "idle" ? qsTr("Idle") : row.status === "requires_action" ? qsTr("Waiting for you") : ""
                                font.pixelSize: 10
                                color: SystemColors.secondaryLabel
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: row.text !== ""
                            text: row.text
                            wrapMode: Text.Wrap
                            font.pixelSize: 11
                            color: SystemColors.secondaryLabel
                        }
                        Loader {
                            Layout.fillWidth: true
                            sourceComponent: subagentConversation
                        }
                    }
                }
            }

            // One session's message to another: the agent's to a subagent, or a subagent's.
            Component {
                id: messageView

                Rectangle {
                    implicitHeight: message.implicitHeight + 12
                    radius: 8
                    color: Qt.alpha(SystemColors.label, 0.05)

                    Column {
                        id: message

                        x: 8
                        y: 6
                        width: parent.width - 16
                        spacing: 2

                        Label {
                            width: parent.width
                            text: row.detail === "to" ? qsTr("To %1").arg(conversation.chat?.sessionName(row.session) ?? "") : qsTr("From %1").arg(conversation.chat?.sessionName(row.session) ?? "")
                            font.pixelSize: 10
                            font.weight: Font.Medium
                            color: SystemColors.secondaryLabel
                        }
                        PlainView {
                            width: parent.width
                            markdown: row.text
                            Component.onCompleted: row.markedText = this
                            marked: conversation.findText
                            markedCaseSensitive: findBar.caseSensitive
                            markedRegularExpression: findBar.regularExpression
                            markedCurrent: row.shownFound
                        }
                    }
                }
            }

            // A subagent's conversation, collapsed under a disclosure (its rows made while open).
            Component {
                id: subagentConversation

                ColumnLayout {
                    spacing: 4

                    T.AbstractButton {
                        id: disclosure

                        implicitWidth: disclosureRow.implicitWidth
                        implicitHeight: disclosureRow.implicitHeight
                        onClicked: row.open = !row.open

                        contentItem: RowLayout {
                            id: disclosureRow

                            spacing: 4

                            IconImage {
                                name: row.open ? "chevron.down" : "chevron.right"
                                sourceSize.width: 9
                                sourceSize.height: 9
                                color: SystemColors.secondaryLabel
                            }
                            Label {
                                text: row.open ? qsTr("Hide its conversation") : qsTr("Show its conversation")
                                font.pixelSize: 11
                                color: SystemColors.secondaryLabel
                            }
                        }
                    }
                    ListView {
                        objectName: "nested"
                        Layout.fillWidth: true
                        Layout.leftMargin: 4
                        visible: row.open
                        implicitHeight: contentHeight
                        interactive: false
                        spacing: 8
                        model: row.open ? conversation.chat.subagent(row.session) : null
                        delegate: rowDelegate
                    }
                }
            }
        }
    }

    // While the agent starts or the session opens.
    Column {
        anchors.centerIn: parent
        visible: conversation.chat.state === "starting" && messages.count === 0
        spacing: 10

        BusyIndicator {
            anchors.horizontalCenter: parent.horizontalCenter
            running: parent.visible
        }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("Starting %1…").arg(conversation.chat.agentName)
            font.pixelSize: 12
            color: SystemColors.secondaryLabel
        }
    }
}
