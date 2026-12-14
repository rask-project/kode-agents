pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

import Rask.Platform

// Images one behind the other, the first in front (a video's frames: at most 5, spread over it),
// and how many there are on top when more than one.
Item {
    id: stack

    property list<string> thumbnails
    property int count: thumbnails.length
    // The front image's side.
    property real edge: 32

    // How far each image behind peeks out.
    readonly property real step: Math.max(3, Math.round(stack.edge / 10))
    readonly property real spread: stack.step * Math.max(0, stack.thumbnails.length - 1)

    implicitWidth: stack.edge + stack.spread
    implicitHeight: stack.edge + stack.spread

    Repeater {
        model: stack.thumbnails

        delegate: Rectangle {
            id: card

            required property string modelData
            required property int index

            x: card.index * stack.step
            y: stack.spread - card.index * stack.step
            z: -card.index
            width: stack.edge
            height: stack.edge
            radius: 4
            clip: true
            color: Qt.alpha(SystemColors.label, 0.1)
            border.width: 1
            border.color: Qt.alpha(SystemColors.label, 0.2)

            Image {
                anchors.fill: parent
                anchors.margins: 1
                source: card.modelData
                fillMode: Image.PreserveAspectCrop
                asynchronous: true
                // The ones behind, dimmer.
                opacity: 1 - Math.min(card.index, 4) * 0.12
            }
        }
    }

    // How many, on top.
    Rectangle {
        visible: stack.count > 1
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.rightMargin: -4
        anchors.topMargin: -4
        z: 1
        width: Math.max(height, counter.implicitWidth + 8)
        height: counter.implicitHeight + 2
        radius: height / 2
        color: SystemColors.controlAccent

        Label {
            id: counter

            anchors.centerIn: parent
            text: stack.count
            font.pixelSize: stack.edge >= 64 ? 11 : 9
            font.weight: Font.DemiBold
            color: "white"
        }
    }
}
