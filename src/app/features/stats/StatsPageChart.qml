// SPDX-License-Identifier: GPL-3.0-or-later
// Time on each page of one document, as one bar per page. A long document gets one bar per few
// pages so that no bar is thinner than three pixels. Clicking a bar opens its first page.
import QtQuick
import QtQuick.Shapes
import Lectern

Item {
    id: chart

    /// Seconds read on each page, in page order.
    property var pages: []
    signal pageClicked(int page)

    readonly property int pageCount: pages.length
    readonly property int perBar: Math.max(1, Math.ceil(pageCount / Math.max(1, Math.floor(plot.width / 3))))
    readonly property var bars: {
        const sums = []
        for (let first = 0; first < pageCount; first += perBar) {
            let seconds = 0
            for (let page = first; page < Math.min(pageCount, first + perBar); ++page)
                seconds += pages[page]
            sums.push(seconds)
        }
        return sums
    }
    readonly property int tallest: Math.max(1, ...bars)
    readonly property real slot: plot.width / Math.max(1, bars.length)
    readonly property int hovered: hover.containsMouse && bars.length > 0
        ? Math.max(0, Math.min(bars.length - 1, Math.floor(hover.mouseX / slot))) : -1
    // Page numbers along the axis: a round step that gives at most eight labels.
    readonly property var ticks: {
        let step = 1
        for (const s of [1, 2, 5, 10, 20, 25, 50, 100, 200, 250, 500, 1000, 2000, 5000]) {
            step = s
            if (pageCount / s <= 8)
                break
        }
        const numbers = [1]
        for (let n = step; n <= pageCount; n += step) {
            if (n > 1)
                numbers.push(n)
        }
        if (pageCount - numbers[numbers.length - 1] > step / 2)
            numbers.push(pageCount)
        return pageCount > 0 ? numbers : []
    }

    // The bars as SVG paths. Read bars get rounded tops; a page never read keeps a low mark, so
    // the strip shows what is still ahead.
    readonly property var paths: {
        const read = [], unread = []
        const height = Math.round(plot.height)
        const gap = slot >= 8 ? 2 : slot >= 4 ? 1 : 0
        for (let i = 0; i < bars.length; ++i) {
            const x = Math.round(i * slot)
            const w = Math.max(1, Math.round((i + 1) * slot) - x - gap)
            if (bars[i] === 0) {
                unread.push(`M${x} ${height - 2}h${w}v2h${-w}Z`)
                continue
            }
            const top = height - Math.max(3, Math.round(height * bars[i] / tallest))
            const r = w >= 6 ? Math.min(3, w / 3) : 0
            read.push(`M${x} ${height}V${top + r}Q${x} ${top} ${x + r} ${top}H${x + w - r}Q${x + w} ${top} ${x + w} ${top + r}V${height}Z`)
        }
        return { read: read.join(""), unread: unread.join("") }
    }

    /// The middle of the bar that holds a page (0-based), in this item's coordinates.
    function pointOf(page) {
        const bar = Math.floor(page / perBar)
        return Qt.point(plot.x + (bar + 0.5) * slot, plot.y + plot.height - 4)
    }

    implicitHeight: 164

    Text {
        x: 0
        y: plot.y - height / 2
        textFormat: Text.PlainText
        text: App.formatDuration(chart.tallest)
        color: Theme.textFaint
        font.pixelSize: Theme.fontXs
        font.features: { "tnum": 1 }
        visible: chart.bars.some(seconds => seconds > 0)
    }
    Rectangle {
        x: plot.x
        y: plot.y
        width: plot.width
        height: 1
        color: Theme.border
        opacity: 0.7
    }

    Item {
        id: plot
        x: 56
        y: 8
        width: parent.width - x
        height: parent.height - y - 26

        Rectangle {
            visible: chart.hovered >= 0
            x: Math.round(chart.hovered * chart.slot) - 2
            width: Math.max(1, Math.round(chart.slot)) + 4
            height: parent.height + 4
            radius: Theme.radiusSm
            color: Theme.hover
        }

        // Every bar in two paths, read and not yet read, so a long document is still one item.
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                fillColor: Theme.dataColors[0]
                strokeWidth: -1
                PathSvg { path: chart.paths.read }
            }
            ShapePath {
                fillColor: Theme.borderStrong
                strokeWidth: -1
                PathSvg { path: chart.paths.unread }
            }
        }

        Rectangle {
            y: parent.height
            width: parent.width
            height: 1
            color: Theme.borderStrong
        }

        MouseArea {
            id: hover
            objectName: "stats-page-plot"
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: chart.pageClicked(chart.hovered * chart.perBar)
        }
    }

    Repeater {
        model: chart.ticks
        Text {
            required property int modelData
            x: Math.max(plot.x, Math.min(chart.width - width, plot.x + (modelData - 0.5) / chart.pageCount * plot.width - width / 2))
            y: plot.y + plot.height + 8
            textFormat: Text.PlainText
            text: modelData
            color: Theme.textFaint
            font.pixelSize: Theme.fontXs
            font.features: { "tnum": 1 }
        }
    }

    StatsChartTip {
        objectName: "stats-page-tip"
        readonly property int first: chart.hovered * chart.perBar
        readonly property int last: Math.min(chart.pageCount, first + chart.perBar) - 1
        readonly property int seconds: chart.hovered >= 0 ? chart.bars[chart.hovered] : 0
        visible: chart.hovered >= 0
        x: Math.max(0, Math.min(chart.width - width, plot.x + (chart.hovered + 0.5) * chart.slot - width / 2))
        y: Math.max(0, plot.y + plot.height - Math.max(3, plot.height * seconds / chart.tallest) - height - 8)
        title: first === last ? qsTr("Page %1").arg(first + 1) : qsTr("Pages %1 to %2").arg(first + 1).arg(last + 1)
        detail: seconds > 0 ? App.formatDuration(seconds) : qsTr("Not read yet")
    }
}
