// SPDX-License-Identifier: GPL-3.0-or-later
// The controls of reading aloud, shown while the reader speaks or explains why it cannot.
import QtQuick
import QtQuick.Effects
import Lectern

Item {
    id: bar

    required property ReadAloud reader
    readonly property bool hasProblem: reader.problem !== ""
    readonly property bool shown: reader.state !== ReadAloud.Stopped || hasProblem

    width: Math.min(hasProblem ? 560 : row.implicitWidth + 24, parent.width - 24)
    height: hasProblem ? Math.max(48, problemText.implicitHeight + 24) : 48
    opacity: shown ? 1 : 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Theme.normal } }

    RectangularShadow {
        anchors.fill: panel
        radius: panel.radius
        blur: 26
        offset: Qt.vector2d(0, 8)
        color: Theme.shadow
        visible: !Theme.highContrast
    }
    Rectangle {
        id: panel
        anchors.fill: parent
        radius: bar.hasProblem ? Theme.radiusLg : height / 2
        color: Theme.raised
        border.width: 1
        border.color: Theme.highContrast ? Theme.border : Theme.borderStrong
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onWheel: wheel => wheel.accepted = true
    }

    // What went wrong, in place of the controls.
    Item {
        anchors.fill: parent
        visible: bar.hasProblem
        Icon {
            id: warning
            x: 16
            anchors.verticalCenter: parent.verticalCenter
            name: "warning-circle"
            filled: true
            size: 18
            color: Theme.warning
        }
        Text {
            id: problemText
            objectName: "speech-problem"
            anchors.left: warning.right
            anchors.leftMargin: 10
            anchors.right: dismiss.left
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: bar.reader.problem
            color: Theme.text
            font.pixelSize: Theme.fontSm
            lineHeight: 1.25
            wrapMode: Text.Wrap
        }
        IconButton {
            id: dismiss
            anchors.right: parent.right
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            width: 26
            height: 26
            iconSize: 14
            iconName: "x"
            tip: qsTr("Dismiss")
            onClicked: bar.reader.stop()
        }
    }

    Row {
        id: row
        anchors.centerIn: parent
        visible: !bar.hasProblem
        spacing: 2

        IconButton { objectName: "speech-previous"; iconName: "skip-back"; tip: qsTr("Previous sentence"); onClicked: bar.reader.previousSentence() }
        IconButton {
            objectName: "speech-toggle"
            width: 34
            height: 34
            iconSize: 18
            iconName: bar.reader.state === ReadAloud.Playing ? "pause" : "play"
            iconColor: Theme.primaryText
            tip: bar.reader.state === ReadAloud.Playing ? qsTr("Pause") : qsTr("Play")
            shortcut: "Ctrl+Shift+R"
            onClicked: bar.reader.toggle()
            background: Rectangle {
                radius: width / 2
                color: parent.hovered ? Theme.primaryHover : Theme.primary
            }
        }
        IconButton { objectName: "speech-next"; iconName: "skip-forward"; tip: qsTr("Next sentence"); onClicked: bar.reader.nextSentence() }
        Item { width: 6; height: 1 }
        Button {
            id: rateButton
            objectName: "speech-rate"
            anchors.verticalCenter: parent.verticalCenter
            kind: "ghost"
            width: 54
            leftPadding: 4
            rightPadding: 4
            text: bar.reader.rate.toFixed(bar.reader.rate * 100 % 25 === 0 && bar.reader.rate * 10 % 5 !== 0 ? 2 : 1) + "×"
            tip: qsTr("Speed")
            onClicked: rateMenu.open()
            Menu {
                id: rateMenu
                y: -height - 6
                Repeater {
                    model: [0.75, 1, 1.25, 1.5, 1.75, 2, 2.5]
                    MenuItem {
                        required property real modelData
                        text: modelData + "×"
                        checkable: true
                        checked: Math.abs(bar.reader.rate - modelData) < 0.01
                        onTriggered: bar.reader.rate = modelData
                    }
                }
            }
        }
        IconButton {
            objectName: "speech-voice"
            visible: bar.reader.voices.length > 1
            iconName: "user-sound"
            tip: qsTr("Voice")
            onClicked: voiceMenu.open()
            Menu {
                id: voiceMenu
                y: -height - 6
                height: Math.min(implicitHeight, 360)
                Repeater {
                    model: bar.reader.voices
                    MenuItem {
                        required property var modelData
                        text: modelData.name + (modelData.language !== "" ? "  ·  " + modelData.language : "")
                        checkable: true
                        checked: bar.reader.voice === modelData.id
                        onTriggered: bar.reader.voice = modelData.id
                    }
                }
            }
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            leftPadding: 6
            rightPadding: 6
            textFormat: Text.PlainText
            text: qsTr("Page %1").arg(bar.reader.page + 1)
            visible: bar.reader.page >= 0
            color: Theme.textMuted
            font.pixelSize: Theme.fontSm
        }
        IconButton { objectName: "speech-stop"; iconName: "x"; tip: qsTr("Stop reading"); onClicked: bar.reader.stop() }
    }
}
