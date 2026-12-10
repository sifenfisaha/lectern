// SPDX-License-Identifier: GPL-3.0-or-later
// Shows short messages from App.toast() at the bottom of the window.
import QtQuick
import Lectern

Item {
    id: host

    property int serial: 0

    ListModel { id: toasts }

    function dismiss(serial) {
        for (let i = 0; i < toasts.count; ++i) {
            if (toasts.get(i).serial === serial) {
                toasts.remove(i)
                return
            }
        }
    }

    Connections {
        target: App
        function onToastRequested(message, kind) {
            if (toasts.count >= 4)
                toasts.remove(0)
            toasts.append({ serial: ++host.serial, message: message, kind: kind })
        }
    }

    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 28
        spacing: 8

        Repeater {
            model: toasts
            Rectangle {
                id: toast
                required property int serial
                required property string message
                required property string kind

                objectName: "toast"
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(row.implicitWidth + 28, host.width - 48)
                height: Math.max(36, label.implicitHeight + 18)
                radius: Theme.radiusLg
                color: Theme.tip
                opacity: 0
                Component.onCompleted: opacity = 1
                Behavior on opacity { NumberAnimation { duration: Theme.normal } }

                Row {
                    id: row
                    anchors.centerIn: parent
                    spacing: 8
                    Icon {
                        anchors.verticalCenter: parent.verticalCenter
                        name: toast.kind === "error" ? "warning-circle" : toast.kind === "success" ? "check-circle" : "info"
                        filled: true
                        size: 16
                        color: toast.kind === "error" ? Theme.danger : toast.kind === "success" ? Theme.success : Theme.tipText
                    }
                    Text {
                        id: label
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, host.width - 110)
                        textFormat: Text.PlainText
                        text: toast.message
                        color: Theme.tipText
                        font.pixelSize: Theme.fontMd
                        wrapMode: Text.Wrap
                    }
                }
                Timer {
                    interval: 2600 + toast.message.length * 45
                    running: true
                    onTriggered: host.dismiss(toast.serial)
                }
                TapHandler {
                    onTapped: host.dismiss(toast.serial)
                }
            }
        }
    }
}
