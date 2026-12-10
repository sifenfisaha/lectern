// SPDX-License-Identifier: GPL-3.0-or-later
// Dark, sepia and high-contrast themes recolour the page; photographs keep their colours.
import QtQuick
import Lectern

QtObject {
    property var view: null
    property var text: Qt.rect(0, 0, 0, 0)
    property color pictureLight
    function paperLightness() {
        // A patch of margin beside the title: paper only.
        const page = view.pageRectInView(0)
        const p = Driver.at(view, page.x + 12, page.y + 12)
        return Driver.lightness(p.x, p.y, 20, 20)
    }
    function picturePixel() {
        const r = view.rectOfText(0, "Bravo paragraph")
        // The picture sits under the Method section, in the left column.
        const p = Driver.at(view, r.x + 60 * view.zoom, r.y + 150 * view.zoom)
        return Driver.pixel(p.x, p.y)
    }
    property var steps: [
        () => { App.theme = "light"; App.openFile(Driver.fixture("twocol.pdf")) },
        () => () => { view = Driver.find("pdf-view"); return view && view.pageCount > 0 },
        // 100%, or the width of the window when the page is wider than that.
        () => { view.fitWidthWithin(1.0, 1.0) },
        () => 400,
        () => { view.scrollToStart() },
        () => () => view.rectOfText(0, "Bravo paragraph").width > 0,
        () => 500,
        () => {
            Driver.check(paperLightness() > 0.97, "light theme: the paper is white, lightness " + paperLightness().toFixed(2))
            pictureLight = picturePixel()
            Driver.check(pictureLight.hsvSaturation > 0.4, "the fixture's picture is colourful where the scenario samples it, saturation " + pictureLight.hsvSaturation.toFixed(2))
            Driver.shot("themes-light")
            Driver.clickName("theme-button")
        },
        () => 400,
        // Choosing the theme already in use must not clear its check mark.
        () => { Driver.clickName("theme-light") },
        () => 300,
        () => { Driver.clickName("theme-button") },
        () => 400,
        () => {
            const light = Driver.find("theme-light"), dark = Driver.find("theme-dark"), recolor = Driver.find("theme-recolor")
            Driver.check(light.mark === true && dark.mark === false, "the menu marks the theme in use, also after it is chosen again")
            Driver.check(recolor.width >= recolor.implicitWidth - 0.5,
                         "the widest row of the menu has the width its label needs: " + recolor.width + " for " + recolor.implicitWidth)
            Driver.shot("themes-menu")
            Driver.clickName("theme-dark")
        },
        () => 700,
        () => {
            Driver.check(App.theme === "dark", "the theme menu switches to dark")
            Driver.check(paperLightness() < 0.15, "dark theme: the paper is dark, lightness " + paperLightness().toFixed(2))
            const title = view.rectOfText(0, "Reading Machines")
            const p = Driver.at(view, title.x, title.y)
            Driver.check(Driver.countColor(p.x, p.y, title.width, title.height, "#d9dce3", 40) > 200, "dark theme: the title is drawn in light ink")
            const now = picturePixel()
            Driver.check(now.hsvSaturation > 0.4 && Math.abs(now.hsvHue - pictureLight.hsvHue) < 0.05,
                         "dark theme: the picture keeps its colours, hue " + pictureLight.hsvHue.toFixed(2) + " -> " + now.hsvHue.toFixed(2))
            Driver.shot("themes-dark")
            App.recolorPages = false
        },
        () => 700,
        () => {
            Driver.check(paperLightness() > 0.97, "with recolouring off the page stays white in the dark theme")
            Driver.shot("themes-dark-plain-pages")
            App.recolorPages = true
            App.theme = "sepia"
        },
        () => 700,
        () => {
            const page = view.pageRectInView(0)
            const p = Driver.at(view, page.x + 20, page.y + 20)
            const paper = Driver.pixel(p.x, p.y)
            Driver.check(paper.r > paper.b + 0.08 && paper.hslLightness > 0.8, "sepia theme: the paper is warm and light, " + paper)
            Driver.shot("themes-sepia")
            App.theme = "contrast"
        },
        () => 700,
        () => {
            Driver.check(paperLightness() < 0.02, "high contrast: the paper is black, lightness " + paperLightness().toFixed(3))
            const title = view.rectOfText(0, "Reading Machines")
            const p = Driver.at(view, title.x, title.y)
            Driver.check(Driver.countColor(p.x, p.y, title.width, title.height, "#ffffff", 12) > 200, "high contrast: the title is pure white")
            Driver.shot("themes-contrast")
            App.theme = "light"
        }
    ]
}
