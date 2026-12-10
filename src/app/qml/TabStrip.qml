// SPDX-License-Identifier: GPL-3.0-or-later
// The open tabs.
import QtQuick
import QtQuick.Templates as T
import Lectern

Item {
    id: strip

    signal openRequested()
    signal paletteRequested()

    implicitHeight: 40

    Divider {
        anchors.bottom: parent.bottom
        width: parent.width
    }

    ListView {
        id: list
        anchors.left: parent.left
        anchors.leftMargin: 6
        anchors.right: actions.left
        anchors.rightMargin: 8
        height: parent.height
        orientation: ListView.Horizontal
        model: App.tabs
        spacing: 2
        clip: true
        interactive: contentWidth > width
        boundsBehavior: Flickable.StopAtBounds
        currentIndex: App.currentTab
        highlightFollowsCurrentItem: false
        onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)

        readonly property real tabWidth: Math.max(110, Math.min(230, (width - 40 - (count - 1) * spacing) / Math.max(count, 1)))

        delegate: T.AbstractButton {
            id: tab
            required property int index
            required property string title
            required property string iconName
            required property string kind
            required property var session
            readonly property bool current: index === App.currentTab
            readonly property bool unsaved: kind === "document" && session && session.unsaved

            objectName: "tab-" + index
            width: list.tabWidth
            height: 34
            y: 6
            hoverEnabled: true
            onClicked: App.currentTab = index

            background: Rectangle {
                topLeftRadius: 8
                topRightRadius: 8
                color: tab.current ? Theme.surface : tab.hovered ? Theme.hover : "transparent"
                border.width: tab.current ? 1 : 0
                border.color: Theme.border
                // The tab in front joins the page below it.
                Rectangle {
                    visible: tab.current
                    x: 1
                    y: parent.height - 1
                    width: parent.width - 2
                    height: 2
                    color: Theme.surface
                }
            }
            contentItem: Item {
                Icon {
                    id: glyph
                    x: 10
                    anchors.verticalCenter: parent.verticalCenter
                    name: tab.iconName
                    size: 15
                    color: tab.current ? Theme.accent : Theme.textMuted
                }
                Text {
                    anchors.left: glyph.right
                    anchors.leftMargin: 8
                    anchors.right: closeButton.left
                    anchors.rightMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: tab.title
                    color: tab.current ? Theme.text : Theme.textMuted
                    font.pixelSize: Theme.fontSm
                    font.weight: tab.current ? Font.Medium : Font.Normal
                    elide: Text.ElideRight
                }
                IconButton {
                    id: closeButton
                    objectName: "tab-close-" + tab.index
                    anchors.right: parent.right
                    anchors.rightMargin: 5
                    anchors.verticalCenter: parent.verticalCenter
                    width: 22
                    height: 22
                    iconSize: 12
                    iconName: tab.unsaved && !hovered ? "circle" : "x"
                    fillWhenChecked: false
                    opacity: tab.hovered || tab.current || tab.unsaved ? 1 : 0
                    tip: qsTr("Close tab")
                    shortcut: "Ctrl+W"
                    onClicked: App.closeTab(tab.index)
                }
            }
            TapHandler {
                acceptedButtons: Qt.MiddleButton
                onTapped: App.closeTab(tab.index)
            }
        }
        footer: Item {
            width: 40
            height: list.height
            IconButton {
                objectName: "tab-new"
                anchors.centerIn: parent
                anchors.verticalCenterOffset: 3
                width: 28
                height: 28
                iconSize: 15
                iconName: "plus"
                tip: qsTr("Open a PDF")
                shortcut: "Ctrl+O"
                onClicked: strip.openRequested()
            }
        }
    }

    Row {
        id: actions
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2

        T.AbstractButton {
            id: paletteButton
            objectName: "palette-button"
            /// A narrow window keeps its room for the tabs: the field shrinks to its icon and its key.
            readonly property bool compact: strip.width < 900
            anchors.verticalCenter: parent.verticalCenter
            width: compact ? 8 + 14 + 9 + paletteKey.width + 5 : 236
            height: 28
            hoverEnabled: true
            onClicked: strip.paletteRequested()
            background: Rectangle {
                radius: Theme.radius
                color: paletteButton.hovered ? Theme.hover : Theme.sunken
                border.width: 1
                border.color: Theme.border
            }
            contentItem: Item {
                Icon {
                    id: paletteIcon
                    x: 8
                    anchors.verticalCenter: parent.verticalCenter
                    name: "magnifying-glass"
                    size: 14
                    color: Theme.textFaint
                }
                Text {
                    visible: !paletteButton.compact
                    anchors.left: paletteIcon.right
                    anchors.leftMargin: 7
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: qsTr("Commands, tabs, files")
                    color: Theme.textFaint
                    font.pixelSize: Theme.fontSm
                }
                Kbd {
                    id: paletteKey
                    anchors.right: parent.right
                    anchors.rightMargin: 5
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Ctrl+K"
                }
            }
            Loader {
                active: paletteButton.compact && paletteButton.hovered && !paletteButton.down
                sourceComponent: Tip {
                    parent: paletteButton
                    visible: true
                    text: qsTr("Commands, tabs, files")
                }
            }
        }
        IconButton {
            objectName: "focus-button"
            anchors.verticalCenter: parent.verticalCenter
            iconName: "corners-out"
            tip: qsTr("Focus mode")
            shortcut: "F11"
            onClicked: App.focusMode = true
        }
    }
}
