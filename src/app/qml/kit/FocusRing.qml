// SPDX-License-Identifier: GPL-3.0-or-later
// The outline a control shows while it has keyboard focus.
import QtQuick
import Lectern

Rectangle {
    property Item target: parent

    anchors.fill: target
    anchors.margins: -Theme.focusRing
    radius: (target && target.radius !== undefined ? target.radius : Theme.radius) + Theme.focusRing
    color: "transparent"
    border.width: Theme.focusRing
    border.color: Theme.accent
}
