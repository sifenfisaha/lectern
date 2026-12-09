// SPDX-License-Identifier: GPL-3.0-or-later
// The scroll bars of a PdfView. Fill the view's parent with it:
//
//   PageView { id: view; anchors.fill: parent }
//   ViewScrollBars { anchors.fill: parent; view: view }
import QtQuick
import Lectern

Item {
    id: bars

    required property PdfView view

    ScrollBar {
        id: vertical
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        orientation: Qt.Vertical
        size: bars.view.contentHeight > 0 ? Math.min(1, bars.view.height / bars.view.contentHeight) : 1
        position: bars.view.contentHeight > 0 ? bars.view.scrollY / bars.view.contentHeight : 0
        active: bars.view.moving || hovered || pressed
        onPositionChanged: {
            if (pressed)
                bars.view.scrollY = position * bars.view.contentHeight
        }
    }
    ScrollBar {
        anchors.left: parent.left
        anchors.right: vertical.left
        anchors.bottom: parent.bottom
        orientation: Qt.Horizontal
        size: bars.view.contentWidth > 0 ? Math.min(1, bars.view.width / bars.view.contentWidth) : 1
        position: bars.view.contentWidth > 0 ? bars.view.scrollX / bars.view.contentWidth : 0
        active: bars.view.moving || hovered || pressed
        onPositionChanged: {
            if (pressed)
                bars.view.scrollX = position * bars.view.contentWidth
        }
    }
}
