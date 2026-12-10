// SPDX-License-Identifier: GPL-3.0-or-later
// Mouse wheel scrolling for a list, the same distance for every notch. Put one inside the list
// and name the list as its view.
//
// A ListView with sections, or with rows of uneven height, estimates its length again as rows
// come into view, and each new estimate ends Qt's own wheel movement early: a notch that
// should move 72 px moves 22. This moves the list by distance instead. A touchpad keeps Qt's
// handling, which follows the fingers and has no movement to cut short.
import QtQuick

MouseArea {
    id: steps

    required property Flickable view
    /// How far one notch moves, as far as Qt's own.
    readonly property real notch: 24 * Qt.styleHints.wheelScrollLines

    // Distances from the top of the list, which hold when the list moves its origin.
    property real goal: 0
    property real shown: 0
    readonly property real first: -view.topMargin
    readonly property real last: Math.max(first, view.contentHeight - view.height + view.bottomMargin)

    // On the list itself, not on its moving content, which is where a list puts its children.
    parent: view
    anchors.fill: parent
    acceptedButtons: Qt.NoButton

    onWheel: (wheel) => {
        const here = view.contentY - view.originY
        const to = Math.max(first, Math.min(last, (move.running ? goal : here) - wheel.angleDelta.y / 120 * notch))
        const byTouchpad = wheel.pixelDelta.x !== 0 || wheel.pixelDelta.y !== 0
        // Left to the list: a touchpad, a sideways turn, a turn with a key held, a list that is
        // held still, and a turn at the end of the list, which the list hands to whatever it
        // sits in.
        if (byTouchpad || wheel.angleDelta.y === 0 || wheel.modifiers !== Qt.NoModifier || !view.interactive
                || Math.abs(to - here) < 0.5) {
            wheel.accepted = false
            return
        }
        goal = to
        move.from = here
        move.to = to
        move.restart()
    }
    onShownChanged: {
        if (move.running)
            view.contentY = view.originY + Math.min(shown, last)
    }

    NumberAnimation {
        id: move
        target: steps
        property: "shown"
        duration: 140
        easing.type: Easing.OutCubic
    }
}
