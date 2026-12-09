// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import Lectern

Icon {
    name: "circle-notch"
    size: 18
    color: Theme.accent
    RotationAnimator on rotation {
        from: 0
        to: 360
        duration: 800
        loops: Animation.Infinite
        running: visible
    }
}
