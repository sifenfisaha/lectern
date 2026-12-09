// SPDX-License-Identifier: GPL-3.0-or-later
// A PdfView that follows the theme: paper, ink and picture handling come from Theme. Use this
// wherever pages are shown, so every view recolours the same way.
import QtQuick
import Lectern

PdfView {
    paperColor: Theme.pagePaper
    inkColor: Theme.pageInk
    recolorAmount: Theme.pageAmount
    chroma: Theme.pageChroma
    contrast: Theme.pageContrast
    pictureDim: Theme.pagePictureDim
    selectionColor: Theme.accent
}
