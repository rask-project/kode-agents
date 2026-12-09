import QtQuick

import Rask.Platform

import KodePlugins.Agents

// An agent's icon, from the registry's (its colors the label's), else its
// name's first letter.
Item {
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
