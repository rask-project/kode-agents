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
// folder's sessions as tabs, any agent in each, several of one agent sharing
// its process; + (or no tab) shows the agents configured — a click opens a
// session with one — and the folder's recent sessions.
Item {
    id: page

    // The window's, from Kode.
    property url folder

    readonly property ChatTabs tabs: Chats.at(page.folder)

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
                    required property string title
                    required property string agentName
                    required property string iconUrl
                    required property string chatState

                    readonly property bool current: tab.index === page.tabs.current

                    width: Math.min(160, Math.max(72, tabRow.implicitWidth + 16))
                    height: 26
                    hoverEnabled: true
                    onClicked: page.tabs.current = tab.index

                    background: Rectangle {
                        radius: 7
                        color: tab.current ? Qt.alpha(SystemColors.label, 0.12) : tab.hovered ? Qt.alpha(SystemColors.label, 0.06) : "transparent"
                    }
                    contentItem: Item {
                        RowLayout {
                            id: tabRow

                            anchors.fill: parent
                            anchors.leftMargin: 8
                            anchors.rightMargin: 4
                            spacing: 5

                            Item {
                                implicitWidth: 14
                                implicitHeight: 14

                                AgentIcon {
                                    anchors.fill: parent
                                    visible: tab.chatState !== "starting"
                                    url: tab.iconUrl
                                    title: tab.agentName
                                }
                                BusyIndicator {
                                    anchors.centerIn: parent
                                    width: 16
                                    height: 16
                                    visible: tab.chatState === "starting"
                                    running: visible
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                text: tab.title
                                elide: Text.ElideRight
                                font.pixelSize: 11
                                color: tab.current ? SystemColors.label : SystemColors.secondaryLabel
                            }
                            T.AbstractButton {
                                id: closeButton

                                implicitWidth: 16
                                implicitHeight: 16
                                opacity: tab.hovered || tab.current ? 1 : 0
                                hoverEnabled: true
                                onClicked: page.tabs.close(tab.index)

                                background: Rectangle {
                                    radius: 4
                                    color: closeButton.hovered ? Qt.alpha(SystemColors.label, 0.12) : "transparent"
                                }
                                contentItem: Item {
                                    IconImage {
                                        anchors.centerIn: parent
                                        name: "xmark"
                                        sourceSize.width: 8
                                        sourceSize.height: 8
                                        color: SystemColors.secondaryLabel
                                    }
                                }

                                HelpTag {
                                    text: qsTr("Close")
                                }
                            }
                        }
                    }

                    HelpTag {
                        text: tab.title === tab.agentName ? tab.agentName : qsTr("%1 — %2").arg(tab.title).arg(tab.agentName)
                    }
                }
            }
            BarButton {
                icon.name: "plus"
                toolTip: qsTr("New Session")
                checked: page.tabs.current < 0
                onClicked: page.tabs.current = -1
            }
            BarButton {
                icon.name: "clock.arrow.circlepath"
                toolTip: qsTr("Past Sessions")
                enabled: page.tabs.sessions.length > 0
                onClicked: sessionsMenu.active = true
            }
        }

        // The agents to start a session with, and the recent sessions.
        Flickable {
            id: pickerScroll

            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.tabs.current < 0
            contentHeight: Math.max(height, picker.implicitHeight + 32)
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
                    text: agentList.count > 0 ? qsTr("Start a Session") : qsTr("No Agents")
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                }
                Label {
                    Layout.fillWidth: true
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
                        onClicked: page.tabs.open(agentRow.index)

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
                Label {
                    Layout.topMargin: 12
                    Layout.leftMargin: 8
                    visible: recentList.count > 0
                    text: qsTr("Recent")
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                    color: SystemColors.secondaryLabel
                }
                ListView {
                    id: recentList

                    Layout.fillWidth: true
                    Layout.preferredHeight: contentHeight
                    interactive: false
                    model: page.tabs.sessions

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
                                Layout.rightMargin: recentRow.hovered ? 0 : 8
                                text: recentRow.modelData.agent
                                font.pixelSize: 10
                                color: SystemColors.tertiaryLabel
                            }
                            // On hover: off the list, without asking (the agent keeps the session).
                            T.AbstractButton {
                                id: forgetButton

                                Layout.rightMargin: 4
                                implicitWidth: 18
                                implicitHeight: 18
                                visible: recentRow.hovered
                                hoverEnabled: true
                                onClicked: page.tabs.forget(recentRow.modelData.id)

                                background: Rectangle {
                                    radius: 4
                                    color: forgetButton.hovered ? Qt.alpha(SystemColors.label, 0.12) : "transparent"
                                }
                                contentItem: Item {
                                    IconImage {
                                        anchors.centerIn: parent
                                        name: "xmark"
                                        sourceSize.width: 8
                                        sourceSize.height: 8
                                        color: SystemColors.secondaryLabel
                                    }
                                }

                                HelpTag {
                                    text: qsTr("Remove from the List")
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
                model: page.tabs

                delegate: Conversation {}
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
                model: page.tabs.sessions

                delegate: MenuItem {
                    required property var modelData

                    text: qsTr("%1 — %2").arg(modelData.title ?? qsTr("Untitled")).arg(modelData.agent)
                    onTriggered: page.tabs.load(modelData.id)
                }

                onObjectAdded: (index, object) => menu.insertItem(index, object)
                onObjectRemoved: (index, object) => menu.removeItem(object)
            }
        }
    }
}
