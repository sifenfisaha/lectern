// SPDX-License-Identifier: GPL-3.0-or-later
// A vertically scrolling area. Put one item inside and set contentHeight to its height.
import QtQuick
import QtQuick.Templates as T
import Lectern

Flickable {
    id: control

    clip: true
    contentWidth: width
    boundsBehavior: Flickable.StopAtBounds
    flickableDirection: Flickable.VerticalFlick
    pixelAligned: true

    T.ScrollBar.vertical: ScrollBar {}
}
