pragma ComponentBehavior: Bound

import QtQuick

import Rask.Platform

// The ×, two strokes: crisp at any size (an SF Symbol is not square, stretched when made so).
Item {
    id: closeMark

    property real length: 9

    Repeater {
        model: [45, -45]

        Rectangle {
            required property int modelData

            anchors.centerIn: parent
            width: closeMark.length
            height: 1.5
            radius: 0.75
            rotation: modelData
            color: SystemColors.secondaryLabel
        }
    }
}
