// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Templates as T
import Lectern

T.MenuSeparator {
    implicitHeight: 9
    topPadding: 4
    bottomPadding: 4
    leftPadding: 6
    rightPadding: 6
    contentItem: Rectangle {
        implicitHeight: 1
        color: Theme.border
    }
}
