// SPDX-License-Identifier: GPL-3.0-or-later
// Find in document: a field, the options, and the count of matches.
import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import Lectern

Item {
    id: bar

    required property SearchController finder
    property bool open: false
    signal dismissed()

    width: Math.min(500, parent.width - 24)
    height: 44
    y: open ? 12 : -height - 24
    opacity: open ? 1 : 0
    visible: opacity > 0
    Behavior on y { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
    Behavior on opacity { NumberAnimation { duration: Theme.fast } }

    function show(text) {
        open = true
        if (text !== undefined && text !== "") {
            field.text = text
            finder.query = text
        }
        field.forceActiveFocus()
        field.selectAll()
    }

    function hide() {
        if (!open)
            return
        open = false
        finder.clear()
        field.text = ""
        dismissed()
    }

    component Toggle: T.AbstractButton {
        id: toggle
        property string label
        property string tip
        width: 28
        height: 26
        checkable: true
        hoverEnabled: true
        // The caret stays in the field, so the reader can flip an option and keep typing.
        focusPolicy: Qt.NoFocus
        background: Rectangle {
            radius: Theme.radiusSm
            color: toggle.checked ? Theme.selected : toggle.hovered ? Theme.hover : "transparent"
            border.width: toggle.checked ? 1 : 0
            border.color: Theme.textFaint
        }
        contentItem: Text {
            textFormat: Text.PlainText
            text: toggle.label
            color: toggle.checked ? Theme.selectedText : Theme.textMuted
            font.pixelSize: Theme.fontSm
            font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        Loader {
            active: toggle.hovered
            sourceComponent: Tip {
                parent: toggle
                visible: true
                text: toggle.tip
            }
        }
    }

    RectangularShadow {
        anchors.fill: panel
        radius: panel.radius
        blur: 24
        offset: Qt.vector2d(0, 8)
        color: Theme.shadow
        visible: !Theme.highContrast
    }
    Rectangle {
        id: panel
        anchors.fill: parent
        radius: Theme.radiusLg
        color: Theme.raised
        border.width: bar.finder.error !== "" ? 2 : 1
        border.color: bar.finder.error !== "" ? Theme.danger : Theme.highContrast ? Theme.border : Theme.borderStrong
    }
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onWheel: wheel => wheel.accepted = true
    }

    Icon {
        id: glass
        x: 14
        anchors.verticalCenter: parent.verticalCenter
        name: "magnifying-glass"
        size: 16
        color: Theme.textFaint
    }
    TextField {
        id: field
        objectName: "find-field"
        anchors.left: glass.right
        anchors.leftMargin: 8
        anchors.right: status.left
        anchors.rightMargin: 8
        height: parent.height
        bare: true
        placeholderText: bar.finder.regex ? qsTr("Find a pattern, for example colou?r") : qsTr("Find in document")
        onTextEdited: bar.finder.query = text
        Keys.onPressed: event => {
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                if (event.modifiers & Qt.ShiftModifier)
                    bar.finder.previous()
                else
                    bar.finder.next()
                event.accepted = true
            } else if (event.key === Qt.Key_Escape) {
                bar.hide()
                event.accepted = true
            }
        }
    }
    Text {
        id: status
        objectName: "find-status"
        anchors.right: options.left
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        textFormat: Text.PlainText
        text: {
            if (bar.finder.query === "")
                return ""
            if (bar.finder.error !== "")
                return qsTr("Not a valid pattern")
            if (bar.finder.count === 0)
                return bar.finder.busy ? qsTr("Searching…") : qsTr("No matches")
            const total = bar.finder.count + (bar.finder.truncated || bar.finder.busy ? "+" : "")
            return bar.finder.current >= 0 ? qsTr("%1 of %2").arg(bar.finder.current + 1).arg(total) : total
        }
        color: bar.finder.error !== "" || (bar.finder.count === 0 && !bar.finder.busy) ? Theme.danger : Theme.textMuted
        font.pixelSize: Theme.fontSm
    }
    Row {
        id: options
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2

        Toggle { objectName: "find-case"; label: "Aa"; tip: qsTr("Match case"); checked: bar.finder.caseSensitive; onToggled: bar.finder.caseSensitive = checked }
        Toggle { objectName: "find-word"; label: "W"; tip: qsTr("Whole words only"); checked: bar.finder.wholeWord; onToggled: bar.finder.wholeWord = checked }
        Toggle { objectName: "find-regex"; label: ".*"; tip: qsTr("Pattern matching (regular expression)"); checked: bar.finder.regex; onToggled: bar.finder.regex = checked }
        Item { width: 4; height: 1 }
        IconButton { objectName: "find-previous"; width: 26; height: 26; iconSize: 14; iconName: "caret-up"; enabled: bar.finder.count > 0; tip: qsTr("Previous match"); shortcut: "Shift+Enter"; onClicked: bar.finder.previous() }
        IconButton { objectName: "find-next"; width: 26; height: 26; iconSize: 14; iconName: "caret-down"; enabled: bar.finder.count > 0; tip: qsTr("Next match"); shortcut: "Enter"; onClicked: bar.finder.next() }
        IconButton { objectName: "find-close"; width: 26; height: 26; iconSize: 14; iconName: "x"; tip: qsTr("Close"); shortcut: "Esc"; onClicked: bar.hide() }
    }
    Text {
        anchors.top: panel.bottom
        anchors.topMargin: 6
        anchors.right: panel.right
        visible: bar.finder.error !== "" && bar.finder.query !== ""
        textFormat: Text.PlainText
        text: bar.finder.error
        color: Theme.danger
        font.pixelSize: Theme.fontSm
    }
}
