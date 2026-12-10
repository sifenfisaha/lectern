// SPDX-License-Identifier: GPL-3.0-or-later
// One side of a comparison: a header with the file and the page, the pages themselves, and
// what the side shows while its document cannot be read yet.
import QtQuick
import Lectern

Item {
    id: pane

    required property DocumentSession session
    required property CompareController controller
    /// True for the side on the left, whose removed text is marked.
    property bool leftSide: true
    /// The colour this side's marks have on the page, for the dot in the header.
    property color markColor
    readonly property alias view: view
    readonly property bool ready: session !== null && session.status === DocumentSession.Ready
    readonly property TextIndex textIndex: ready ? session.text : null
    readonly property bool textless: controller.phase === CompareController.NoText
        && session !== null && (controller.problemFile === "" || controller.problemFile === session.fileName)

    signal contextMenuRequested(PdfView view, point position)

    Rectangle {
        id: header
        width: parent.width
        height: 36
        color: Theme.surface

        Divider {
            anchors.bottom: parent.bottom
            width: parent.width
        }
        Rectangle {
            id: dot
            x: 14
            anchors.verticalCenter: parent.verticalCenter
            width: 10
            height: 10
            radius: 3
            color: pane.markColor
            border.width: 1
            border.color: Theme.borderStrong
        }
        Text {
            id: fileLabel
            objectName: pane.leftSide ? "compare-left-name" : "compare-right-name"
            anchors.left: dot.right
            anchors.leftMargin: 8
            anchors.right: pageLabel.left
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            textFormat: Text.PlainText
            text: pane.session ? pane.session.fileName : ""
            color: Theme.text
            font.pixelSize: Theme.fontSm
            font.weight: Font.DemiBold
            elide: Text.ElideMiddle
        }
        Text {
            id: pageLabel
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            visible: pane.ready && view.pageCount > 0
            textFormat: Text.PlainText
            text: qsTr("Page %1 of %2").arg(view.currentPage + 1).arg(view.pageCount)
            color: Theme.textMuted
            font.pixelSize: Theme.fontSm
            font.features: ({ "tnum": 1 })
        }
    }

    Rectangle {
        id: stage
        anchors.top: header.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        color: Theme.canvas
        clip: true

        PageView {
            id: view
            objectName: pane.leftSide ? "compare-left-view" : "compare-right-view"
            anchors.fill: parent
            session: pane.session
            onContextMenuRequested: position => pane.contextMenuRequested(view, position)
        }
        ViewScrollBars {
            anchors.fill: parent
            view: view
        }
        // The side under the pointer leads the scrolling, so its scroll bar can be dragged too.
        HoverHandler {
            onHoveredChanged: {
                if (hovered)
                    pane.controller.lead(view)
            }
        }

        // Scanned pages are read in the background, which takes a while. Say so on this side.
        Rectangle {
            id: chip
            objectName: pane.leftSide ? "compare-left-chip" : "compare-right-chip"
            readonly property bool scanning: pane.textIndex !== null && pane.textIndex.scanned && !pane.textIndex.complete
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 16
            width: chipRow.implicitWidth + 28
            height: 32
            radius: 16
            color: Theme.raised
            border.width: 1
            border.color: Theme.borderStrong
            opacity: scanning || pane.textless ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Theme.normal } }
            Row {
                id: chipRow
                anchors.centerIn: parent
                spacing: 8
                Spinner {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: chip.scanning
                    size: 14
                }
                Icon {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !chip.scanning
                    name: "scan"
                    size: 15
                    color: Theme.warning
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    // Sized from the stage, not the chip, which is sized from this text.
                    width: Math.max(0, Math.min(implicitWidth, stage.width - 110))
                    textFormat: Text.PlainText
                    text: chip.scanning
                        ? qsTr("Reading scanned text, page %1 of %2").arg(pane.textIndex.indexedPages).arg(pane.textIndex.pageCount)
                        : qsTr("No text could be read from this document")
                    color: Theme.textMuted
                    font.pixelSize: Theme.fontSm
                    elide: Text.ElideRight
                }
            }
        }

        // ---- What shows before the pages are there ----

        Column {
            anchors.centerIn: parent
            visible: pane.session !== null && pane.session.status === DocumentSession.Loading
            spacing: 12
            Spinner {
                anchors.horizontalCenter: parent.horizontalCenter
                size: 24
            }
            Text {
                textFormat: Text.PlainText
                text: pane.session ? qsTr("Opening %1").arg(pane.session.fileName) : ""
                color: Theme.textMuted
                font.pixelSize: Theme.fontMd
            }
        }

        EmptyState {
            objectName: pane.leftSide ? "compare-left-failed" : "compare-right-failed"
            anchors.centerIn: parent
            width: Math.min(340, parent.width - 48)
            visible: pane.session !== null && pane.session.status === DocumentSession.Failed
            iconName: "file-x"
            title: qsTr("This file could not be opened")
            text: pane.session ? pane.session.errorText : ""
            actionText: qsTr("Close comparison")
            onAction: App.closeTab(App.currentTab)
        }

        Card {
            id: passwordCard
            objectName: pane.leftSide ? "compare-left-password" : "compare-right-password"
            /// The session reports the same message before and after a wrong password, so the
            /// card remembers whether the reader has tried one.
            property bool tried: false

            function unlock() {
                tried = true
                pane.session.unlock(passwordField.text)
            }

            anchors.centerIn: parent
            visible: pane.session !== null && pane.session.status === DocumentSession.NeedsPassword
            width: Math.min(340, parent.width - 48)
            height: passwordColumn.implicitHeight + 40
            onVisibleChanged: {
                if (visible) {
                    passwordField.selectAll()
                    passwordField.forceActiveFocus()
                }
            }
            Column {
                id: passwordColumn
                anchors.centerIn: parent
                width: parent.width - 40
                spacing: 12
                Icon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    name: "lock-key"
                    size: 30
                    color: Theme.accent
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    textFormat: Text.PlainText
                    text: qsTr("This document is locked")
                    color: Theme.text
                    font.pixelSize: Theme.fontLg
                    font.weight: Font.DemiBold
                }
                Text {
                    objectName: pane.leftSide ? "compare-left-password-message" : "compare-right-password-message"
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    textFormat: Text.PlainText
                    text: passwordCard.tried ? qsTr("That password did not open it. Try again.")
                        : qsTr("Enter its password to compare it.")
                    color: passwordCard.tried ? Theme.danger : Theme.textMuted
                    font.pixelSize: Theme.fontSm
                    wrapMode: Text.Wrap
                }
                TextField {
                    id: passwordField
                    objectName: pane.leftSide ? "compare-left-password-field" : "compare-right-password-field"
                    width: parent.width
                    echoMode: TextInput.Password
                    placeholderText: qsTr("Password")
                    onAccepted: passwordCard.unlock()
                }
                Button {
                    objectName: pane.leftSide ? "compare-left-unlock" : "compare-right-unlock"
                    width: parent.width
                    kind: "primary"
                    text: qsTr("Unlock")
                    onClicked: passwordCard.unlock()
                }
            }
        }
    }
}
