// SPDX-License-Identifier: GPL-3.0-or-later
// Shown in place of a page whose feature is not part of this build, or failed to load.
import QtQuick
import Lectern

Rectangle {
    property string kind
    property string problem

    color: Theme.canvas

    EmptyState {
        anchors.centerIn: parent
        iconName: "wrench"
        title: qsTr("This page is not available")
        text: problem !== "" ? problem : qsTr("This build of Lectern leaves out the “%1” feature.").arg(kind)
    }
}
