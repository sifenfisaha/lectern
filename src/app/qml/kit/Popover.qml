// SPDX-License-Identifier: GPL-3.0-or-later
// A floating panel with a soft shadow. The base of menus and dialogs.
import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import Lectern

T.Popup {
    id: control

    popupType: T.Popup.Item
    padding: 8
    margins: 8
    implicitWidth: Math.max(implicitBackgroundWidth + leftInset + rightInset, contentWidth + leftPadding + rightPadding)
    implicitHeight: Math.max(implicitBackgroundHeight + topInset + bottomInset, contentHeight + topPadding + bottomPadding)

    background: Item {
        RectangularShadow {
            anchors.fill: panel
            radius: panel.radius
            blur: 28
            spread: 0
            offset: Qt.vector2d(0, 10)
            color: Theme.shadow
            visible: !Theme.highContrast
        }
        Rectangle {
            id: panel
            anchors.fill: parent
            radius: Theme.radiusLg
            color: Theme.raised
            border.width: 1
            border.color: Theme.highContrast ? Theme.border : Theme.borderStrong
        }
    }
    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.fast }
        NumberAnimation { property: "scale"; from: 0.97; to: 1; duration: Theme.normal; easing.type: Easing.OutCubic }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; to: 0; duration: Theme.fast }
    }
}
