pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.impl
import QtQuick.Layouts

import Rask.Controls
import Rask.Platform

import KodePlugins.Agents

// What the agent asks the user (docs/AGENTS.md, stage A7: elicitation/create)
// in a conversation: a form from its schema, or a link to open; Accept,
// Decline, Cancel.
Rectangle {
    id: card

    required property Chat chat
    required property int entry
    required property string message
    required property string title
    required property string status
    // The link, for a link's card.
    required property string url
    required property var fields
    required property var values
    required property string error

    readonly property bool pending: card.status === "pending"

    function setValue(name: string, value: var) {
        card.chat.setElicitationValue(card.entry, name, value);
    }

    implicitHeight: content.implicitHeight + 16
    radius: 8
    color: "transparent"
    border.width: 1
    border.color: Qt.alpha(SystemColors.label, card.pending ? 0.2 : 0.1)

    ColumnLayout {
        id: content

        x: 8
        y: 8
        width: parent.width - 16
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            IconImage {
                Layout.alignment: Qt.AlignTop
                name: card.url !== "" ? "link" : "list.bullet.rectangle"
                sourceSize.width: 13
                sourceSize.height: 13
                color: SystemColors.secondaryLabel
            }
            Label {
                Layout.fillWidth: true
                text: card.title !== "" ? card.title : card.message
                wrapMode: Text.Wrap
                font.pixelSize: 12
                font.weight: Font.Medium
            }
        }
        Label {
            Layout.fillWidth: true
            visible: card.title !== "" && card.message !== ""
            text: card.message
            wrapMode: Text.Wrap
            font.pixelSize: 12
        }
        Label {
            Layout.fillWidth: true
            visible: card.url !== ""
            text: card.url
            elide: Text.ElideMiddle
            font.pixelSize: 11
            color: SystemColors.secondaryLabel
        }

        Repeater {
            model: card.fields

            delegate: ColumnLayout {
                id: field

                required property var modelData
                readonly property string kind: modelData.kind
                readonly property string name: modelData.name

                Layout.fillWidth: true
                enabled: card.pending
                spacing: 3

                Label {
                    visible: field.kind !== "boolean"
                    text: field.modelData.required ? qsTr("%1 *").arg(field.modelData.title) : field.modelData.title
                    font.pixelSize: 11
                    font.weight: Font.Medium
                }
                Label {
                    Layout.fillWidth: true
                    visible: field.modelData.description !== ""
                    text: field.modelData.description
                    wrapMode: Text.Wrap
                    font.pixelSize: 11
                    color: SystemColors.secondaryLabel
                }
                TextField {
                    Layout.fillWidth: true
                    visible: ["text", "email", "uri", "date", "date-time", "number", "integer"].includes(field.kind)
                    text: card.values[field.name] !== undefined ? String(card.values[field.name]) : ""
                    placeholderText: field.kind === "date" ? qsTr("YYYY-MM-DD") : field.kind === "date-time" ? qsTr("YYYY-MM-DDThh:mm:ssZ") : field.kind === "email" ? qsTr("name@example.com") : field.kind === "uri" ? qsTr("https://") : ""
                    inputMethodHints: field.kind === "number" ? Qt.ImhFormattedNumbersOnly : field.kind === "integer" ? Qt.ImhDigitsOnly : field.kind === "email" ? Qt.ImhEmailCharactersOnly : field.kind === "uri" ? Qt.ImhUrlCharactersOnly : Qt.ImhNone
                    onTextEdited: card.setValue(field.name, text)
                }
                CheckBox {
                    visible: field.kind === "boolean"
                    text: field.modelData.required ? qsTr("%1 *").arg(field.modelData.title) : field.modelData.title
                    checked: card.values[field.name] === true
                    onToggled: card.setValue(field.name, checked)
                }
                // A choice among a few: radio buttons; among more: a pop-up.
                Repeater {
                    model: field.kind === "choice" && field.modelData.options.length <= 4 ? field.modelData.options : []

                    delegate: RadioButton {
                        required property var modelData

                        text: modelData.title
                        checked: card.values[field.name] === modelData.value
                        onToggled: card.setValue(field.name, modelData.value)
                    }
                }
                ComboBox {
                    Layout.fillWidth: true
                    visible: field.kind === "choice" && field.modelData.options.length > 4
                    model: field.kind === "choice" ? field.modelData.options : []
                    textRole: "title"
                    valueRole: "value"
                    currentIndex: field.modelData.options.findIndex(option => option.value === card.values[field.name])
                    displayText: currentIndex < 0 ? qsTr("Choose…") : currentText
                    onActivated: card.setValue(field.name, currentValue)
                }
                Repeater {
                    id: multiple

                    property var chosen: card.values[field.name] ?? []

                    model: field.kind === "multiple" ? field.modelData.options : []

                    delegate: CheckBox {
                        required property var modelData

                        text: modelData.title
                        checked: multiple.chosen.includes(modelData.value)
                        onToggled: {
                            const value = modelData.value;
                            multiple.chosen = checked ? multiple.chosen.concat([value]) : multiple.chosen.filter(other => other !== value);
                            card.setValue(field.name, multiple.chosen);
                        }
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: card.error !== ""
            text: card.error
            wrapMode: Text.Wrap
            font.pixelSize: 11
            color: "#e5484d"
        }
        Flow {
            Layout.fillWidth: true
            visible: card.pending
            spacing: 6
            layoutDirection: Qt.RightToLeft

            Button {
                text: card.url !== "" ? qsTr("Open Link") : qsTr("Accept")
                highlighted: true
                onClicked: {
                    if (card.url === "") {
                        card.chat.acceptElicitation(card.entry);
                        return;
                    }
                    const url = card.chat.openElicitation(card.entry);
                    if (url !== "")
                        Qt.openUrlExternally(url);
                }
            }
            Button {
                text: qsTr("Decline")
                onClicked: card.chat.declineElicitation(card.entry)
            }
            Button {
                text: qsTr("Cancel")
                onClicked: card.chat.cancelElicitation(card.entry)
            }
        }
        Label {
            visible: !card.pending
            text: {
                switch (card.status) {
                case "accepted":
                    return qsTr("Sent");
                case "declined":
                    return qsTr("Declined");
                case "opened":
                    return qsTr("Waiting for %1 to finish…").arg(card.chat.agentName);
                case "completed":
                    return qsTr("Done");
                default:
                    return qsTr("Cancelled");
                }
            }
            font.pixelSize: 11
            color: SystemColors.secondaryLabel
        }
    }
}
