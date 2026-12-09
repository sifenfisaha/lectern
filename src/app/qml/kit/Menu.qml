// SPDX-License-Identifier: GPL-3.0-or-later
// A menu of MenuItem and MenuSeparator rows.
import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import Lectern

T.Menu {
    id: control

    popupType: T.Popup.Item
    padding: 4
    margins: 8
    overlap: 4
    implicitWidth: Math.max(190, contentItem.implicitWidth + leftPadding + rightPadding)
    implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding

    delegate: MenuItem {}

    contentItem: ListView {
        implicitWidth: {
            let widest = 0
            for (let i = 0; i < control.count; ++i)
                widest = Math.max(widest, control.itemAt(i).implicitWidth)
            return widest
        }
        implicitHeight: contentHeight
        model: control.contentModel
        interactive: contentHeight > height
        clip: true
        currentIndex: control.currentIndex
        boundsBehavior: Flickable.StopAtBounds
    }
    background: Item {
        RectangularShadow {
            anchors.fill: panel
            radius: panel.radius
            blur: 28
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
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; to: 0; duration: Theme.fast }
    }
}
