// SPDX-License-Identifier: GPL-3.0-or-later
// The square that stands for an attached file: its type's icon on a quiet tile.
import QtQuick
import Lectern

Rectangle {
    id: tile

    property string iconName: "file"
    property bool working: false

    implicitWidth: 36
    implicitHeight: 36
    radius: Theme.radius + 2
    color: Theme.sunken
    border.width: Theme.highContrast ? 1 : 0
    border.color: Theme.border

    Icon {
        anchors.centerIn: parent
        visible: !tile.working
        name: tile.iconName
        size: Math.round(tile.height * 0.55)
        color: Theme.textMuted
    }
    Spinner {
        anchors.centerIn: parent
        visible: tile.working
        size: Math.round(tile.height * 0.45)
    }
}
