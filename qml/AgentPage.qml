pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Layouts
import QtQuick.Templates as T

import Rask.Controls
import Rask.Dialogs
import Rask.Platform
import Rask.Window

import KodePlugins.Agents

// The Agent page (docs/AGENTS.md, stages A2, A5), a panel page: the window's
// folder's sessions as tabs, any agent in each, several of one agent sharing
// its process (a double click on a tab renames it); + (or no tab) shows the
// agents configured — a click starts one and shows its past sessions in the
// folder (its own where it lists them) and New Session: a tab opens once one
// is chosen; × deletes a session on the agent (confirmed) where it can, else
// takes it off the list (the agent keeps it).
Item {
    id: page

    // The window's, from Kode.
    property url folder

    readonly property ChatTabs tabs: Chats.at(page.folder)
    // An agent that does not tell its sign-in (OpenCode): its ways shown on request, not as a step.
    property bool offeringSignIn: false

    // The registry, refreshed once a day while it may be (A15: the downloaded agents' versions).
    Component.onCompleted: AgentRegistry.load()
    Component.onDestruction: page.tabs.stopBrowsing()

    // A past session's ×: deleted on its agent once confirmed, else off the list.
    function removeSession(session) {
        if (!session.deletable) {
            page.tabs.forget(session.id);
            return;
        }
        deleteAlert.sessionId = session.id;
        deleteAlert.informativeText = qsTr("“%1” is deleted from %2: it cannot be opened again.").arg(session.title ?? qsTr("Untitled")).arg(session.agent);
        deleteAlert.open();
    }

    Alert {
        id: deleteAlert

        property string sessionId

        window: page.Window.window
        style: Alert.Warning
        text: qsTr("Delete the Session?")
        buttons: [qsTr("Delete"), qsTr("Cancel")]
        onFinished: button => {
            if (button === 0)
                page.tabs.remove(deleteAlert.sessionId);
        }
    }

    Alert {
        id: signOutAlert

        window: page.Window.window
        style: Alert.Warning
        text: qsTr("Sign Out of %1?").arg(page.tabs.browsingName)
        informativeText: qsTr("The agent's own sign-in goes: its command line is signed out too, and its sessions need a sign-in again.")
        buttons: [qsTr("Sign Out"), qsTr("Cancel")]
        onFinished: button => {
            if (button === 0)
                page.tabs.signOut();
        }
    }

    Alert {
        id: failedAlert

        window: page.Window.window
        style: Alert.Warning
        text: qsTr("The Session Was Not Deleted")
    }

    Connections {
        function onFailed(message: string) {
            failedAlert.informativeText = message;
            failedAlert.open();
        }

        target: page.tabs
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 8
        spacing: 6

        // The tabs, then a new one and the past sessions.
        RowLayout {
            Layout.fillWidth: true
            visible: tabBar.count > 0
            spacing: 2

            ListView {
                id: tabBar

                Layout.fillWidth: true
                Layout.preferredHeight: 26
                orientation: ListView.Horizontal
                spacing: 2
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: page.tabs
                currentIndex: page.tabs.current
                highlightMoveDuration: 0

                delegate: T.AbstractButton {
                    id: tab

                    required property int index
                    required property Chat chat
                    required property string title
                    required property string agentName
                    required property string iconUrl
                    required property string chatState

                    readonly property bool current: tab.index === page.tabs.current
                    property bool renaming: false

                    width: tab.renaming ? 200 : Math.min(180, Math.max(80, tabRow.implicitWidth + 12))
                    height: tabBar.height
                    hoverEnabled: true
                    onClicked: page.tabs.current = tab.index
                    onDoubleClicked: {
                        page.tabs.current = tab.index;
                        tab.renaming = true;
                    }

                    // As the Konsoll plugin's tabs: the title centered, × at the left (the current one's, else on hover)
                    // in place of the agent's icon.
                    background: GlassSurface {
                        radius: 7
                        // The current tab denser, washed with the accent, as Rask's TabStripButton.
                        density: tab.current ? 1.3 : 1
                        tint: SystemColors.controlAccent
                        tintStrength: tab.current ? 0.15 : 0
                        borderColor: tab.current ? Qt.alpha(SystemColors.controlAccent, 0.5) : Qt.alpha(SystemColors.label, tabHover.hovered ? 0.18 : 0.10)
                    }

                    // Over the × too: a handler is not blocked by the button.
                    HoverHandler {
                        id: tabHover
                    }
                    contentItem: Item {
                        RowLayout {
                            id: tabRow

                            anchors.fill: parent
                            anchors.leftMargin: 3
                            anchors.rightMargin: 9
                            spacing: 4

                            Item {
                                implicitWidth: 20
                                implicitHeight: 20

                                AgentIcon {
                                    anchors.centerIn: parent
                                    width: 14
                                    height: 14
                                    visible: !closeButton.visible && tab.chatState !== "starting"
                                    url: tab.iconUrl
                                    title: tab.agentName
                                }
                                BusyIndicator {
                                    anchors.centerIn: parent
                                    width: 16
                                    height: 16
                                    visible: !closeButton.visible && tab.chatState === "starting"
                                    running: visible
                                }
                                T.AbstractButton {
                                    id: closeButton

                                    anchors.fill: parent
                                    visible: tab.current || tabHover.hovered
                                    hoverEnabled: true
                                    onClicked: page.tabs.close(tab.index)

                                    background: Rectangle {
                                        radius: 5
                                        color: closeButton.hovered ? Qt.alpha(SystemColors.label, closeButton.down ? 0.18 : 0.12) : "transparent"
                                    }
                                    contentItem: CloseMark {}

                                    HelpTag {
                                        text: qsTr("Close")
                                    }
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                visible: !tab.renaming
                                text: tab.title
                                elide: Text.ElideRight
                                horizontalAlignment: Text.AlignHCenter
                                font.pixelSize: 11
                                color: tab.current ? SystemColors.label : SystemColors.secondaryLabel
                            }
                            // Return or leaving it keeps the name, Escape drops it.
                            TextField {
                                id: titleField

                                property bool dropped: false

                                Layout.fillWidth: true
                                visible: tab.renaming
                                font.pixelSize: 11
                                padding: 2
                                selectByMouse: true
                                onVisibleChanged: {
                                    if (!visible)
                                        return;
                                    dropped = false;
                                    text = tab.title;
                                    selectAll();
                                    forceActiveFocus();
                                }
                                // Return and the focus leaving both finish it: renamed once.
                                onEditingFinished: {
                                    if (dropped)
                                        return;
                                    dropped = true;
                                    tab.chat.rename(text);
                                    tab.renaming = false;
                                }
                                Keys.onEscapePressed: {
                                    dropped = true;
                                    tab.renaming = false;
                                }
                            }
                        }
                    }

                    HelpTag {
                        text: tab.title === tab.agentName ? tab.agentName : qsTr("%1 — %2").arg(tab.title).arg(tab.agentName)
                        visible: !tab.renaming
                    }
                }
            }
            // Find in the session shown (A14).
            BarButton {
                readonly property Conversation shown: conversations.count > page.tabs.current ? conversations.itemAt(page.tabs.current) as Conversation : null

                visible: page.tabs.current >= 0
                icon.name: "magnifyingglass"
                toolTip: qsTr("Find in the Conversation")
                checked: shown?.finding ?? false
                onClicked: {
                    if (!shown)
                        return;
                    if (shown.finding)
                        shown.hideFind();
                    else
                        shown.showFind();
                }
            }
            // The session shown as Markdown (A14).
            BarButton {
                visible: page.tabs.current >= 0
                icon.name: "square.and.arrow.up"
                toolTip: qsTr("Export the Conversation")
                onClicked: (conversations.count > page.tabs.current ? conversations.itemAt(page.tabs.current) as Conversation : null)?.showExport()
            }
            // The agents' reads and edits shown in the editor as they happen.
            BarButton {
                icon.name: "eye"
                toolTip: page.tabs.follow ? qsTr("Stop Following the Agent") : qsTr("Follow the Agent")
                checked: page.tabs.follow
                onClicked: page.tabs.follow = !page.tabs.follow
            }
            BarButton {
                icon.name: "plus"
                toolTip: qsTr("New Session")
                checked: page.tabs.current < 0
                onClicked: page.tabs.current = -1
            }
        }

        // The agents to start a session with; one picked: its past sessions and a new one.
        Flickable {
            id: pickerScroll

            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.tabs.current < 0
            contentHeight: Math.max(height, picker.implicitHeight + 32)
            // A tab shown instead: the agent picked ends unless a tab has it.
            onVisibleChanged: {
                if (!visible)
                    page.tabs.stopBrowsing();
            }
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: OverlayScrollBar {}

            ColumnLayout {
                id: picker

                x: (pickerScroll.width - width) / 2
                y: Math.max(16, (pickerScroll.height - implicitHeight) / 2)
                width: Math.min(pickerScroll.width - 16, 320)
                spacing: 8

                Label {
                    Layout.alignment: Qt.AlignHCenter
                    visible: page.tabs.browsing < 0
                    text: agentList.count > 0 ? qsTr("Start a Session") : qsTr("No Agents")
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                }
                Label {
                    Layout.fillWidth: true
                    visible: page.tabs.browsing < 0
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: agentList.count > 0 ? qsTr("Pick an agent to work in this folder.") : qsTr("Add one in Settings > Plugins > Agents.")
                    font.pixelSize: 11
                    color: SystemColors.secondaryLabel
                }
                ListView {
                    id: agentList

                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    Layout.preferredHeight: contentHeight
                    visible: page.tabs.browsing < 0
                    interactive: false
                    spacing: 2
                    model: ConfiguredAgents

                    delegate: T.AbstractButton {
                        id: agentRow

                        required property int index
                        required property string name
                        required property string iconUrl

                        width: ListView.view.width
                        height: 40
                        hoverEnabled: true
                        onClicked: page.tabs.browse(agentRow.index)

                        background: Rectangle {
                            radius: 8
                            color: agentRow.down ? Qt.alpha(SystemColors.label, 0.14) : agentRow.hovered ? Qt.alpha(SystemColors.label, 0.07) : "transparent"
                        }
                        contentItem: RowLayout {
                            spacing: 10

                            AgentIcon {
                                Layout.leftMargin: 8
                                implicitWidth: 24
                                implicitHeight: 24
                                url: agentRow.iconUrl
                                title: agentRow.name
                            }
                            Label {
                                Layout.fillWidth: true
                                text: agentRow.name
                                elide: Text.ElideRight
                                font.pixelSize: 13
                            }
                            IconImage {
                                Layout.rightMargin: 8
                                name: "chevron.right"
                                sourceSize.width: 9
                                sourceSize.height: 9
                                color: SystemColors.tertiaryLabel
                                visible: agentRow.hovered
                            }
                        }
                    }
                }
                // The agent picked: back, its name, a new session, its past sessions.
                RowLayout {
                    Layout.fillWidth: true
                    visible: page.tabs.browsing >= 0
                    spacing: 8

                    BarButton {
                        Layout.alignment: Qt.AlignTop
                        icon.name: "chevron.left"
                        toolTip: qsTr("Agents")
                        onClicked: page.tabs.stopBrowsing()
                    }
                    AgentIcon {
                        Layout.alignment: Qt.AlignTop
                        Layout.topMargin: 2
                        implicitWidth: 24
                        implicitHeight: 24
                        url: page.tabs.browsingIconUrl
                        title: page.tabs.browsingName
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 1

                        Label {
                            Layout.fillWidth: true
                            text: page.tabs.browsingName
                            elide: Text.ElideRight
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
                        }
                        // Its sign-in, where it tells it: two lines at most as the panel narrows.
                        Label {
                            Layout.fillWidth: true
                            visible: text !== ""
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            elide: Text.ElideRight
                            font.pixelSize: 11
                            color: SystemColors.secondaryLabel
                            text: {
                                switch (page.tabs.browsingAuthState) {
                                case "authenticated":
                                    return page.tabs.browsingAccount !== "" ? qsTr("Signed in · %1").arg(page.tabs.browsingAccount) : qsTr("Signed in");
                                case "unauthenticated":
                                    return qsTr("Signed out");
                                case "not_required":
                                    return qsTr("No sign-in needed");
                                default:
                                    return "";
                                }
                            }
                        }
                    }
                    BarButton {
                        Layout.alignment: Qt.AlignTop
                        visible: page.tabs.browsingAuthState === "" && page.tabs.browsingSignInMethods.length > 0
                        checkable: true
                        checked: page.offeringSignIn
                        icon.name: "person.crop.circle"
                        toolTip: qsTr("Sign In…")
                        onClicked: page.offeringSignIn = !page.offeringSignIn
                    }
                    BarButton {
                        Layout.alignment: Qt.AlignTop
                        visible: page.tabs.browsingCanSignOut
                        icon.name: "rectangle.portrait.and.arrow.right"
                        toolTip: qsTr("Sign Out…")
                        onClicked: signOutAlert.open()
                    }
                }
                // Signed out, or asked for where the agent does not tell (OpenCode: it runs without, a
                // sign-in picks a provider): its ways to sign in; one in Terminal, Continue once done.
                Flow {
                    Layout.fillWidth: true
                    visible: (page.tabs.browsingAuthState === "unauthenticated" || (page.tabs.browsingAuthState === "" && page.offeringSignIn)) && !page.tabs.browsingSigningIn
                    spacing: 6

                    Repeater {
                        model: page.tabs.browsingSignInMethods

                        delegate: Button {
                            required property var modelData

                            text: modelData.terminal ? qsTr("%1 in a Terminal…").arg(modelData.name) : modelData.name
                            onClicked: {
                                page.offeringSignIn = false;
                                page.tabs.signIn(modelData.id);
                            }

                            HelpTag {
                                text: parent.modelData.description ?? ""
                            }
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    visible: page.tabs.browsingSigningIn
                    spacing: 6

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        font.pixelSize: 11
                        color: SystemColors.secondaryLabel
                        text: qsTr("Sign in in the terminal, then press Continue.")
                    }
                    Button {
                        text: qsTr("Continue")
                        highlighted: true
                        onClicked: page.tabs.continueSignIn()
                    }
                }
                Button {
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    visible: page.tabs.browsing >= 0
                    enabled: page.tabs.browsingState !== "failed"
                    highlighted: true
                    text: qsTr("New Session")
                    onClicked: page.tabs.open(page.tabs.browsing)
                }
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: 8
                    visible: page.tabs.browsingState === "starting" || page.tabs.browsingState === "listing"
                    spacing: 6

                    BusyIndicator {
                        implicitWidth: 16
                        implicitHeight: 16
                        running: parent.visible
                    }
                    Label {
                        text: page.tabs.browsingState === "starting" ? qsTr("Starting %1…").arg(page.tabs.browsingName) : qsTr("Asking for its sessions…")
                        font.pixelSize: 11
                        color: SystemColors.secondaryLabel
                    }
                }
                Label {
                    Layout.fillWidth: true
                    Layout.topMargin: 8
                    visible: page.tabs.browsing >= 0 && page.tabs.browsingError !== ""
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: page.tabs.browsingError
                    font.pixelSize: 11
                    color: SystemColors.secondaryLabel
                }
                Label {
                    Layout.topMargin: 12
                    Layout.leftMargin: 8
                    visible: page.tabs.browsing >= 0 && page.tabs.browsingState === "ready"
                    text: recentList.count > 0 ? qsTr("Sessions") : qsTr("No past sessions in this folder.")
                    font.pixelSize: 11
                    font.weight: recentList.count > 0 ? Font.DemiBold : Font.Normal
                    color: SystemColors.secondaryLabel
                }
                ListView {
                    id: recentList

                    Layout.fillWidth: true
                    Layout.preferredHeight: contentHeight
                    visible: page.tabs.browsing >= 0
                    interactive: false
                    model: page.tabs.agentSessions

                    delegate: T.AbstractButton {
                        id: recentRow

                        required property var modelData

                        width: ListView.view.width
                        height: 26
                        hoverEnabled: true
                        onClicked: page.tabs.load(recentRow.modelData.id)

                        background: Rectangle {
                            radius: 6
                            color: recentRow.hovered ? Qt.alpha(SystemColors.label, 0.07) : "transparent"
                        }
                        contentItem: RowLayout {
                            spacing: 6

                            Label {
                                Layout.leftMargin: 8
                                Layout.fillWidth: true
                                text: recentRow.modelData.title ?? qsTr("Untitled")
                                elide: Text.ElideRight
                                font.pixelSize: 12
                            }
                            Label {
                                Layout.rightMargin: forgetButton.visible ? 0 : 8
                                text: recentRow.modelData.when ?? ""
                                font.pixelSize: 10
                                color: SystemColors.tertiaryLabel
                            }
                            // On hover: deleted on the agent (asked first), else off the list without
                            // asking (the agent keeps it).
                            T.AbstractButton {
                                id: forgetButton

                                Layout.rightMargin: 4
                                implicitWidth: 18
                                implicitHeight: 18
                                visible: recentRow.hovered
                                hoverEnabled: true
                                onClicked: page.removeSession(recentRow.modelData)

                                background: Rectangle {
                                    radius: 4
                                    color: forgetButton.hovered ? Qt.alpha(SystemColors.label, 0.12) : "transparent"
                                }
                                contentItem: CloseMark {
                                    length: 8
                                }

                                HelpTag {
                                    text: recentRow.modelData.deletable ? qsTr("Delete Session…") : qsTr("Remove from the List")
                                }
                            }
                        }
                    }
                }
            }
        }

        // A conversation per tab, each keeping its scroll.
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.tabs.current >= 0
            currentIndex: page.tabs.current

            Repeater {
                id: conversations

                model: page.tabs

                delegate: Conversation {
                    id: conversationTab

                    required property int index

                    // Ask Agent: the session shown takes the focus.
                    focusAsked: page.tabs.focusAsked && conversationTab.index === page.tabs.current
                    onFocusTaken: page.tabs.focusTaken()
                }
            }
        }
    }
}
