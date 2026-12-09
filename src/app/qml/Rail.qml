// SPDX-License-Identifier: GPL-3.0-or-later
// The strip at the left edge: the app's own pages, the theme, and settings.
import QtQuick
import Lectern

Rectangle {
    id: rail

    /// The kind of the tab in front, to mark its button.
    property string currentKind

    implicitWidth: 52
    color: Theme.window

    component RailButton: IconButton {
        property string kind
        width: 36
        height: 36
        iconSize: 20
        checked: rail.currentKind === kind
        onClicked: App.openPage(kind)

        Rectangle {
            x: -8
            anchors.verticalCenter: parent.verticalCenter
            width: 3
            height: parent.checked ? 18 : 0
            radius: 2
            color: Theme.accent
            Behavior on height { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
        }
        // A count a page wants the reader to see, such as flashcards due today.
        Rectangle {
            id: badge
            readonly property int count: App.badges[parent.kind] ?? 0
            objectName: "rail-badge-" + parent.kind
            visible: count > 0
            anchors.right: parent.right
            anchors.top: parent.top
            height: 15
            width: Math.max(15, badgeText.implicitWidth + 8)
            radius: height / 2
            color: Theme.accent
            border.width: 1.5
            border.color: Theme.window
            Text {
                id: badgeText
                anchors.centerIn: parent
                text: badge.count > 99 ? "99+" : badge.count
                color: Theme.accentText
                font.pixelSize: 9
                font.weight: Font.DemiBold
            }
        }
    }

    Column {
        anchors.top: parent.top
        anchors.topMargin: 8
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 4

        Rectangle {
            width: 32
            height: 32
            radius: 9
            anchors.horizontalCenter: parent.horizontalCenter
            color: Theme.accent
            Icon {
                anchors.centerIn: parent
                name: "book-open-text"
                filled: true
                size: 19
                color: Theme.accentText
            }
        }
        Item { width: 1; height: 8 }
        RailButton { objectName: "rail-home"; kind: "home"; iconName: "books"; tip: qsTr("Library") }
        RailButton { objectName: "rail-stats"; kind: "stats"; iconName: "chart-bar"; tip: qsTr("Reading stats") }
        RailButton { objectName: "rail-flashcards"; kind: "flashcards"; iconName: "cards"; tip: qsTr("Flashcards") }
        RailButton { objectName: "rail-graph"; kind: "graph"; iconName: "graph"; tip: qsTr("Graph of your library") }
        RailButton { objectName: "rail-plugins"; kind: "plugins"; iconName: "puzzle-piece"; tip: qsTr("Plugins") }
    }

    Column {
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 10
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 4

        IconButton {
            id: themeButton
            objectName: "theme-button"
            width: 36
            height: 36
            iconSize: 20
            iconName: Theme.name === "dark" ? "moon" : Theme.name === "sepia" ? "coffee" : Theme.name === "contrast" ? "circle-half" : "sun"
            tip: qsTr("Theme")
            onClicked: themeMenu.open()

            Menu {
                id: themeMenu
                x: parent.width + 6
                y: parent.height - height
                MenuItem { objectName: "theme-system"; text: qsTr("Match the system"); checkable: true; checked: App.theme === "system"; onTriggered: App.theme = "system" }
                MenuSeparator {}
                MenuItem { objectName: "theme-light"; text: qsTr("Light"); checkable: true; checked: App.theme === "light"; onTriggered: App.theme = "light" }
                MenuItem { objectName: "theme-dark"; text: qsTr("Dark"); checkable: true; checked: App.theme === "dark"; onTriggered: App.theme = "dark" }
                MenuItem { objectName: "theme-sepia"; text: qsTr("Sepia"); checkable: true; checked: App.theme === "sepia"; onTriggered: App.theme = "sepia" }
                MenuItem { objectName: "theme-contrast"; text: qsTr("High contrast"); checkable: true; checked: App.theme === "contrast"; onTriggered: App.theme = "contrast" }
                MenuSeparator {}
                MenuItem { objectName: "theme-recolor"; text: qsTr("Recolour pages to match"); checkable: true; checked: App.recolorPages; onTriggered: App.recolorPages = !App.recolorPages }
            }
        }
        RailButton { objectName: "rail-settings"; kind: "settings"; iconName: "gear-six"; tip: qsTr("Settings"); shortcut: "Ctrl+," }
    }

    Divider {
        anchors.right: parent.right
        height: parent.height
    }
}
