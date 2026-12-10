// SPDX-License-Identifier: GPL-3.0-or-later
// Reading time per day or per week as bars, with today marked and the details of a hovered bar.
import QtQuick
import QtQuick.Shapes
import Lectern

Item {
    id: chart

    /// The bars, as StatsModel.buckets gives them.
    property var buckets: []
    property bool weekly: false
    /// Seconds a bar holds on average; drawn as a dashed line.
    property real average: 0

    readonly property int count: buckets.length
    readonly property real slot: plot.width / Math.max(1, count)
    readonly property real barWidth: Math.max(3, Math.min(32, Math.floor(slot * (count > 20 ? 0.6 : 0.42))))
    readonly property int hovered: hover.containsMouse && count > 0
        ? Math.max(0, Math.min(count - 1, Math.floor(hover.mouseX / slot))) : -1
    readonly property bool empty: buckets.every(bar => bar.seconds === 0)
    // The vertical scale: a round step that fits the tallest bar in at most four lines. Past an
    // hour the step is whole hours, so no label reads "1 h 30 min".
    readonly property var yScale: {
        const tallest = Math.max(0, ...buckets.map(bar => bar.seconds))
        const minutes = tallest <= 3600 ? [5, 10, 15, 20, 30, 60]
                                        : [60, 120, 180, 240, 360, 480, 600, 720, 900, 1200, 1800, 2400, 3600]
        let step = minutes[minutes.length - 1] * 60
        for (const m of minutes) {
            if (tallest <= m * 60 * 4) {
                step = m * 60
                break
            }
        }
        const lines = Math.max(1, Math.ceil(tallest / step))
        return { step: step, lines: lines, top: step * lines }
    }

    function yOf(seconds) {
        return plot.height * (1 - seconds / yScale.top)
    }

    implicitHeight: 236

    // The scale's lines and their labels.
    Repeater {
        model: chart.yScale.lines + 1
        Item {
            required property int index
            y: plot.y + Math.round(chart.yOf(index * chart.yScale.step))
            width: chart.width
            Text {
                width: plot.x - 12
                y: -height / 2
                horizontalAlignment: Text.AlignRight
                textFormat: Text.PlainText
                text: index === 0 ? "0" : App.formatDuration(index * chart.yScale.step)
                color: Theme.textFaint
                font.pixelSize: Theme.fontXs
                font.features: { "tnum": 1 }
            }
            Rectangle {
                x: plot.x
                width: plot.width
                height: 1
                color: index === 0 ? Theme.borderStrong : Theme.border
                opacity: index === 0 ? 1 : 0.7
            }
        }
    }

    Item {
        id: plot
        x: 56
        y: 10
        width: parent.width - x
        height: parent.height - y - 28

        Repeater {
            model: chart.buckets
            Item {
                id: column
                required property var modelData
                required property int index
                readonly property bool isHovered: index === chart.hovered

                x: index * chart.slot
                width: chart.slot
                height: plot.height

                // Today, or this week, stands on a soft band.
                Rectangle {
                    anchors.fill: parent
                    anchors.leftMargin: Math.min(4, chart.slot * 0.08)
                    anchors.rightMargin: anchors.leftMargin
                    anchors.bottomMargin: -26
                    radius: Theme.radius
                    color: column.isHovered ? Theme.hover : Theme.accentSoft
                    opacity: column.isHovered ? 1 : 0.6
                    visible: column.modelData.current || column.isHovered
                }
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    width: chart.barWidth
                    height: column.modelData.seconds > 0 ? Math.max(2, plot.height - chart.yOf(column.modelData.seconds)) : 0
                    topLeftRadius: Math.min(4, width / 3)
                    topRightRadius: topLeftRadius
                    color: Theme.dataColors[0]
                    Behavior on height { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: parent.height + 8
                    visible: text !== ""
                    textFormat: Text.PlainText
                    text: column.modelData.label
                    color: column.modelData.current ? Theme.accent : Theme.textFaint
                    font.pixelSize: Theme.fontXs
                    font.weight: column.modelData.current ? Font.DemiBold : Font.Normal
                }
            }
        }

        Shape {
            anchors.fill: parent
            // A line that would sit on the baseline says nothing.
            visible: chart.average > 0 && plot.height - chart.yOf(chart.average) >= 4
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: Theme.textMuted
                strokeWidth: 1
                strokeStyle: ShapePath.DashLine
                dashPattern: [3, 3]
                fillColor: "transparent"
                startX: 0
                startY: Math.round(chart.yOf(chart.average)) + 0.5
                PathLine { x: plot.width; y: Math.round(chart.yOf(chart.average)) + 0.5 }
            }
        }

        Text {
            anchors.centerIn: parent
            visible: chart.empty
            textFormat: Text.PlainText
            text: qsTr("No reading in this period")
            color: Theme.textMuted
            font.pixelSize: Theme.fontMd
        }

        MouseArea {
            id: hover
            objectName: "stats-time-plot"
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.NoButton
        }
    }

    StatsChartTip {
        objectName: "stats-time-tip"
        readonly property var bar: chart.hovered >= 0 ? chart.buckets[chart.hovered] : null
        visible: bar !== null
        x: Math.max(0, Math.min(chart.width - width, plot.x + (chart.hovered + 0.5) * chart.slot - width / 2))
        y: bar ? Math.max(0, plot.y + chart.yOf(bar.seconds) - height - 8) : 0
        title: bar ? bar.title : ""
        detail: {
            if (!bar)
                return ""
            if (bar.seconds === 0)
                return qsTr("No reading")
            const parts = [App.formatDuration(bar.seconds),
                           bar.pages === 1 ? qsTr("1 page") : qsTr("%1 pages").arg(bar.pages)]
            if (chart.weekly)
                parts.push(bar.days === 1 ? qsTr("1 day") : qsTr("%1 days").arg(bar.days))
            return parts.join("  ·  ")
        }
    }
}
