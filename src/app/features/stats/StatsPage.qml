// SPDX-License-Identifier: GPL-3.0-or-later
// Reading stats: how much, how fast and how regularly the reader reads, and where the time went.
// The page is one list: the dashboard is its header and the history table its rows, so a long
// history scrolls with the page and only the rows in view exist.
import QtQuick
import QtQuick.Templates as T
import Lectern

Rectangle {
    id: page
    objectName: "stats-page"

    property bool active: false
    readonly property StatsModel stats: StatsModel {
        active: page.active
    }

    readonly property int contentWidth: Math.min(1080, width - 64)
    readonly property int margin: Math.round((width - contentWidth) / 2)

    readonly property var ranges: [
        { value: "week", range: StatsModel.Week, text: qsTr("7 days"), period: qsTr("the last 7 days"), before: qsTr("last week") },
        { value: "month", range: StatsModel.Month, text: qsTr("30 days"), period: qsTr("the last 30 days"), before: qsTr("last month") },
        { value: "quarter", range: StatsModel.Quarter, text: qsTr("12 weeks"), period: qsTr("the last 12 weeks"), before: qsTr("last quarter") },
        { value: "year", range: StatsModel.Year, text: qsTr("Year"), period: qsTr("the last year"), before: qsTr("last year") }
    ]
    readonly property var currentRange: ranges.find(entry => entry.range === stats.range) ?? ranges[0]
    readonly property var histories: [
        { value: "sessions", history: StatsModel.Sessions, text: qsTr("Sessions") },
        { value: "documents", history: StatsModel.Documents, text: qsTr("Documents") }
    ]
    readonly property bool showingSessions: stats.history === StatsModel.Sessions
    // The history table's columns. The header and every row read this one list.
    readonly property var columns: showingSessions ? [
        { key: "title", label: qsTr("Document") },
        { key: "span", label: qsTr("Time"), width: 180 },
        { key: "pages", label: qsTr("Pages"), width: 90, right: true },
        { key: "seconds", label: qsTr("Duration"), width: 110, right: true }
    ] : [
        { key: "title", label: qsTr("Document") },
        { key: "seconds", label: qsTr("Time read"), width: 110, right: true },
        { key: "pagesRead", label: qsTr("Pages read"), width: 120, right: true },
        { key: "progress", label: qsTr("Progress"), width: 170, gap: 32 },
        { key: "lastRead", label: qsTr("Last read"), width: 110, right: true }
    ]
    readonly property int tableWidth: contentWidth - 40

    function columnWidth(column) {
        if (column.width !== undefined)
            return column.width + (column.gap ?? 0)
        return columns.reduce((rest, other) => rest - (other.width === undefined ? 0 : other.width + (other.gap ?? 0)), tableWidth)
    }

    function cellText(row, key) {
        // Between a switch of the table and the refresh that follows, a row can lack a column.
        if (row[key] === undefined)
            return ""
        switch (key) {
        case "title": return row.title
        case "span": return row.span
        case "pages": return number(row.pages)
        case "seconds": return App.formatDuration(row.seconds)
        case "pagesRead": return row.pageCount > 0 ? qsTr("%1 of %2").arg(number(row.pagesRead)).arg(number(row.pageCount)) : number(row.pagesRead)
        case "progress": return qsTr("%1%").arg(Math.round(row.progress * 100))
        case "lastRead": return row.lastRead
        }
        return ""
    }

    function openDocument(doc, pageIndex) {
        if (!doc.exists)
            App.toast(qsTr("%1 is no longer at %2").arg(doc.title).arg(doc.path), "error")
        else
            App.openFile(doc.path, pageIndex)
    }

    function count(n, one, many) {
        return n === 1 ? one : many.arg(number(n))
    }

    /// A whole number with the locale's digit grouping: 1,034.
    function number(n) {
        return Number(n ?? 0).toLocaleString(Qt.locale(), "f", 0)
    }

    color: Theme.window

    // Nothing read yet, or no library to read from.
    Scroller {
        anchors.fill: parent
        visible: !stats.hasReading
        contentHeight: emptyColumn.height + 80

        Column {
            id: emptyColumn
            x: page.margin
            y: 40
            width: page.contentWidth
            spacing: 24

            Column {
                spacing: 2
                Text {
                    textFormat: Text.PlainText
                    text: qsTr("Reading stats")
                    color: Theme.text
                    font.pixelSize: Theme.font2xl
                    font.letterSpacing: -0.4
                    font.weight: Font.DemiBold
                }
                Text {
                    textFormat: Text.PlainText
                    text: qsTr("Time, speed and history of your reading")
                    color: Theme.textMuted
                    font.pixelSize: Theme.fontSm
                }
            }

            Card {
                objectName: "stats-empty"
                width: parent.width
                height: 380
                clip: true

                // A faint sketch of the chart that will grow here.
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    spacing: 10
                    opacity: Theme.highContrast ? 0 : 1
                    Repeater {
                        model: [0.28, 0.42, 0.2, 0.55, 0.36, 0.62, 0.3, 0.48, 0.25, 0.4, 0.58, 0.34, 0.5, 0.22]
                        Rectangle {
                            required property real modelData
                            anchors.bottom: parent.bottom
                            width: 26
                            height: 110 * modelData
                            topLeftRadius: 4
                            topRightRadius: 4
                            color: Theme.sunken
                        }
                    }
                }

                EmptyState {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 56
                    iconName: stats.available ? "chart-bar" : "warning-circle"
                    title: stats.available ? qsTr("No reading yet") : qsTr("Reading history is unavailable")
                    text: stats.available
                        ? qsTr("Lectern counts the time each page is in front of you. Open a PDF and read for a minute, and your time, speed and history appear here.")
                        : qsTr("The library database could not be opened, so reading time is not being recorded.")
                    actionText: stats.available ? qsTr("Open PDF") : ""
                    actionIcon: "folder-open"
                    onAction: page.Window.window.chooseFiles()
                }
            }
        }
    }

    ListView {
        id: list
        objectName: "stats-list"
        anchors.fill: parent
        visible: stats.hasReading
        model: stats.rows
        header: dashboard
        delegate: historyRow
        footer: historyEnd
        section.property: page.showingSessions ? "section" : ""
        section.delegate: daySection
        // No row is current, so the view never scrolls on its own to show one.
        currentIndex: -1
        keyNavigationEnabled: false
        clip: true

        // A ListView holds its first row still and lets the header grow upwards, which would
        // scroll the page whenever the dashboard changes height. Keep the distance from the
        // top of the page instead.
        property real fromTop: 0
        property bool keeping: false
        onContentYChanged: {
            if (!keeping)
                fromTop = contentY - originY
        }
        onOriginYChanged: {
            keeping = true
            contentY = originY + fromTop
            keeping = false
        }
        boundsBehavior: Flickable.StopAtBounds
        pixelAligned: true
        T.ScrollBar.vertical: ScrollBar {}
        WheelSteps {
            view: list
        }
    }

    // The history's heading, pinned while its rows fill the page.
    Rectangle {
        visible: list.visible && list.headerItem !== null && list.contentY > list.headerItem.y + list.headerItem.historyY
        // The page colour behind the rounded corners, so rows do not show through them.
        x: page.margin
        width: page.contentWidth
        height: pinned.height
        color: Theme.window
        HistoryTop {
            id: pinned
            switchName: "stats-history-pinned"
            width: parent.width
        }
    }

    // The side edges of the history card, drawn by each row so that the card scrolls in pieces.
    component CardBand: Item {
        width: ListView.view ? ListView.view.width : page.width
        Rectangle {
            x: page.margin
            width: page.contentWidth
            height: parent.height
            color: Theme.surface
        }
        Rectangle {
            x: page.margin
            width: 1
            height: parent.height
            color: Theme.border
        }
        Rectangle {
            x: page.margin + page.contentWidth - 1
            width: 1
            height: parent.height
            color: Theme.border
        }
    }

    component CardHeading: Item {
        property string title
        property string subtitle
        height: 40
        Column {
            spacing: 2
            Text {
                textFormat: Text.PlainText
                text: parent.parent.title
                color: Theme.text
                font.pixelSize: Theme.fontLg
                font.weight: Font.DemiBold
            }
            Text {
                textFormat: Text.PlainText
                text: parent.parent.subtitle
                color: Theme.textMuted
                font.pixelSize: Theme.fontSm
            }
        }
    }

    // The top of the history card: its title, the switch and the column names. The dashboard
    // ends with one; a second stays pinned above the rows once that one scrolls away.
    component HistoryTop: Item {
        id: top
        property string switchName: "stats-history"
        height: 112
        clip: true

        Rectangle {
            width: parent.width
            height: parent.height + 20
            radius: Theme.radiusLg
            color: Theme.surface
            border.width: 1
            border.color: Theme.border
        }
        CardHeading {
            x: 20
            y: 18
            title: qsTr("History")
            subtitle: page.showingSessions
                ? qsTr("%1 in %2").arg(page.count(stats.rows.count, qsTr("1 session"), qsTr("%1 sessions"))).arg(page.currentRange.period)
                : qsTr("Every document you have read, all time")
        }
        Segmented {
            objectName: top.switchName
            anchors.right: parent.right
            anchors.rightMargin: 20
            y: 22
            value: page.histories.find(entry => entry.history === stats.history).value
            options: page.histories
            onActivated: value => stats.history = page.histories.find(entry => entry.value === value).history
        }
        Row {
            x: 20
            y: 84
            Repeater {
                model: page.columns
                SectionLabel {
                    required property var modelData
                    width: page.columnWidth(modelData)
                    leftPadding: modelData.gap ?? 0
                    horizontalAlignment: modelData.right ? Text.AlignRight : Text.AlignLeft
                    text: modelData.label
                }
            }
        }
        Rectangle {
            x: 20
            y: parent.height - 1
            width: parent.width - 40
            height: 1
            color: Theme.border
        }
    }

    Component {
        id: dashboard

        Column {
            id: board
            readonly property var summary: stats.summary
            readonly property var focusDoc: stats.focus
            readonly property real historyY: historyTop.y

            x: page.margin
            width: page.contentWidth
            topPadding: 40
            spacing: 16

            Item {
                id: heading
                readonly property bool stacked: width < titles.implicitWidth + controls.implicitWidth + 32
                width: parent.width
                height: stacked ? titles.implicitHeight + 16 + controls.height : Math.max(titles.implicitHeight, controls.height)

                Column {
                    id: titles
                    y: heading.stacked ? 0 : Math.round((heading.height - implicitHeight) / 2)
                    spacing: 2
                    Text {
                        textFormat: Text.PlainText
                        text: qsTr("Reading stats")
                        color: Theme.text
                        font.pixelSize: Theme.font2xl
                        font.letterSpacing: -0.4
                        font.weight: Font.DemiBold
                    }
                    Text {
                        textFormat: Text.PlainText
                        text: {
                            const docs = stats.documents
                            const total = docs.reduce((sum, doc) => sum + doc.seconds, 0)
                            return page.count(docs.length, qsTr("%1 in 1 document"), qsTr("%2 across %1 documents"))
                                .arg(App.formatDuration(total))
                        }
                        color: Theme.textMuted
                        font.pixelSize: Theme.fontSm
                    }
                }

                Row {
                    id: controls
                    x: heading.stacked ? 0 : heading.width - width
                    y: heading.stacked ? titles.implicitHeight + 16 : Math.round((heading.height - height) / 2)
                    spacing: 8

                    Segmented {
                        objectName: "stats-range"
                        value: page.currentRange.value
                        options: page.ranges
                        onActivated: value => stats.range = page.ranges.find(entry => entry.value === value).range
                    }
                    ComboBox {
                        id: documentFilter
                        objectName: "stats-document"
                        readonly property var choices: [{ id: 0, title: qsTr("All documents") }].concat(
                            stats.documents.map(doc => ({ id: doc.id, title: doc.title })))
                        width: 230
                        model: choices
                        textRole: "title"
                        currentIndex: Math.max(0, choices.findIndex(choice => choice.id === stats.document))
                        onActivated: index => stats.document = choices[index].id
                    }
                }
            }

            Grid {
                id: tiles
                readonly property real tileWidth: Math.floor((width - (columns - 1) * spacing) / columns)
                width: parent.width
                columns: width >= 900 ? 5 : width >= 560 ? 3 : 2
                spacing: 12

                StatsTile {
                    objectName: "stats-tile-time"
                    readonly property int change: board.summary.previousSeconds > 0
                        ? Math.round((board.summary.seconds - board.summary.previousSeconds) / board.summary.previousSeconds * 100) : 0
                    width: tiles.tileWidth
                    label: qsTr("Time read")
                    iconName: "clock"
                    value: board.summary.seconds > 0 ? App.formatDuration(board.summary.seconds) : qsTr("0 min")
                    caption: {
                        if (board.summary.previousSeconds === 0 || board.summary.seconds === 0)
                            return board.summary.seconds > 0 ? qsTr("On %1 of %2 days").arg(board.summary.readingDays).arg(board.summary.days)
                                                             : qsTr("Nothing in %1").arg(page.currentRange.period)
                        if (change >= 1)
                            return qsTr("Up %1% on %2").arg(change).arg(page.currentRange.before)
                        if (change <= -1)
                            return qsTr("Down %1% on %2").arg(-change).arg(page.currentRange.before)
                        return qsTr("Same as %1").arg(page.currentRange.before)
                    }
                    captionIcon: board.summary.previousSeconds > 0 && board.summary.seconds > 0
                        ? (change >= 1 ? "trend-up" : change <= -1 ? "trend-down" : "") : ""
                    captionColor: captionIcon === "trend-up" ? Theme.success : Theme.textMuted
                }
                StatsTile {
                    objectName: "stats-tile-pages"
                    width: tiles.tileWidth
                    label: qsTr("Pages read")
                    iconName: "book-open-text"
                    value: page.number(board.summary.pages)
                    caption: board.summary.pages > 0
                        ? qsTr("About %1 a day").arg(Math.max(1, Math.round(board.summary.pages / board.summary.days)))
                        : qsTr("A page counts after 3 seconds")
                }
                StatsTile {
                    objectName: "stats-tile-speed"
                    width: tiles.tileWidth
                    label: qsTr("Reading speed")
                    iconName: "gauge"
                    value: board.summary.wordsPerMinute > 0 ? qsTr("%1 words a minute").arg(board.summary.wordsPerMinute) : qsTr("Not yet")
                    caption: board.summary.pagesPerHour > 0
                        ? qsTr("%1 pages an hour, all time").arg(board.summary.pagesPerHour)
                        : qsTr("Shows after a few pages")
                }
                StatsTile {
                    objectName: "stats-tile-streak"
                    width: tiles.tileWidth
                    // A streak is a habit, so it counts every document even when one is chosen.
                    label: stats.document !== 0 ? qsTr("Streak, all documents") : qsTr("Streak")
                    iconName: "flame"
                    value: page.count(board.summary.streak ?? 0, qsTr("1 day"), qsTr("%1 days"))
                    caption: board.summary.streak
                        ? qsTr("Longest %1").arg(page.count(board.summary.longestStreak, qsTr("1 day"), qsTr("%1 days")))
                        : qsTr("Read today to start one")
                }
                StatsTile {
                    objectName: "stats-tile-sessions"
                    width: tiles.tileWidth
                    label: qsTr("Sessions")
                    iconName: "stack"
                    value: page.number(board.summary.sessions)
                    caption: board.summary.sessions > 0
                        ? qsTr("%1 on average").arg(App.formatDuration(board.summary.averageSession))
                        : qsTr("None in %1").arg(page.currentRange.period)
                }
            }

            Card {
                width: parent.width
                height: timeColumn.implicitHeight + 40

                Column {
                    id: timeColumn
                    x: 20
                    y: 18
                    width: parent.width - 40
                    spacing: 18

                    Item {
                        width: parent.width
                        height: 40
                        CardHeading {
                            title: qsTr("Reading time")
                            subtitle: (stats.weekly ? qsTr("By week over %1") : qsTr("By day over %1")).arg(page.currentRange.period)
                        }
                        Row {
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.topMargin: 3
                            spacing: 8
                            visible: board.summary.seconds > 0
                            // The dashed line's key.
                            Row {
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 3
                                Repeater {
                                    model: 3
                                    Rectangle { width: 3; height: 1; color: Theme.textMuted }
                                }
                            }
                            Text {
                                textFormat: Text.PlainText
                                text: stats.weekly
                                    ? qsTr("%1 a week on average").arg(App.formatDuration(Math.round(board.summary.seconds / Math.max(1, stats.buckets.length))))
                                    : qsTr("%1 a day on average").arg(App.formatDuration(board.summary.dailyAverage))
                                color: Theme.textMuted
                                font.pixelSize: Theme.fontSm
                            }
                        }
                    }

                    StatsTimeChart {
                        objectName: "stats-time-chart"
                        width: parent.width
                        buckets: stats.buckets
                        weekly: stats.weekly
                        average: board.summary.seconds > 0 ? board.summary.seconds / Math.max(1, stats.buckets.length) : 0
                    }
                }
            }

            Card {
                visible: board.focusDoc.id !== undefined
                width: parent.width
                height: pageColumn.implicitHeight + 40

                Column {
                    id: pageColumn
                    x: 20
                    y: 18
                    width: parent.width - 40
                    spacing: 18

                    Item {
                        width: parent.width
                        height: 40
                        CardHeading {
                            width: parent.width - pageFacts.width - 24
                            title: qsTr("Time per page")
                            subtitle: board.focusDoc.inferred ? qsTr("%1, read most recently").arg(board.focusDoc.title ?? "") : (board.focusDoc.title ?? "")
                        }
                        Text {
                            id: pageFacts
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.topMargin: 3
                            textFormat: Text.PlainText
                            text: {
                                const doc = board.focusDoc
                                if (doc.id === undefined)
                                    return ""
                                const read = qsTr("%1 of %2 pages read").arg(page.number(doc.pagesRead)).arg(page.number(doc.pageCount))
                                return doc.pagesRead > 0 ? qsTr("%1  ·  %2 a page").arg(read).arg(App.formatDuration(Math.round(doc.seconds / doc.pagesRead))) : read
                            }
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontSm
                        }
                    }

                    StatsPageChart {
                        objectName: "stats-page-chart"
                        width: parent.width
                        pages: board.focusDoc.pages ?? []
                        onPageClicked: index => page.openDocument(board.focusDoc, index)
                    }
                }
            }

            HistoryTop {
                id: historyTop
                width: parent.width
            }
        }
    }

    Component {
        id: daySection
        CardBand {
            required property string section
            height: 40
            Text {
                x: page.margin + 20
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 6
                textFormat: Text.PlainText
                text: parent.section
                color: Theme.textMuted
                font.pixelSize: Theme.fontSm
                font.weight: Font.DemiBold
            }
        }
    }

    Component {
        id: historyRow

        T.AbstractButton {
            id: rowItem
            required property var row
            required property int index

            objectName: "stats-row"
            width: ListView.view.width
            height: 48
            leftPadding: page.margin + 20
            rightPadding: page.margin + 20
            hoverEnabled: true
            focusPolicy: Qt.NoFocus
            onClicked: page.openDocument(row, -1)

            background: CardBand {
                Rectangle {
                    x: page.margin + 8
                    y: 2
                    width: page.contentWidth - 16
                    height: parent.height - 4
                    radius: Theme.radius
                    color: rowItem.down ? Theme.pressed : Theme.hover
                    visible: rowItem.hovered
                }
                Rectangle {
                    x: page.margin + 20
                    width: page.contentWidth - 40
                    height: 1
                    color: Theme.border
                    opacity: 0.7
                    visible: rowItem.index > 0 && rowItem.ListView.section === rowItem.ListView.previousSection
                }
            }

            contentItem: Row {
                Repeater {
                    model: page.columns
                    Item {
                        id: cell
                        required property var modelData
                        readonly property bool missing: modelData.key === "title" && !rowItem.row.exists
                        width: page.columnWidth(modelData)
                        height: rowItem.availableHeight

                        Text {
                            id: cellText
                            x: cell.modelData.gap ?? 0
                            width: cell.modelData.key === "progress" ? 40 : parent.width - x - (cell.modelData.key === "title" ? 16 : 0)
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.verticalCenterOffset: cell.missing ? -8 : 0
                            horizontalAlignment: cell.modelData.right ? Text.AlignRight : Text.AlignLeft
                            textFormat: Text.PlainText
                            text: page.cellText(rowItem.row, cell.modelData.key)
                            color: cell.missing ? Theme.textFaint : cell.modelData.key === "title" ? Theme.text : Theme.textMuted
                            font.pixelSize: Theme.fontMd
                            font.weight: cell.modelData.key === "title" ? Font.Medium : Font.Normal
                            font.features: { "tnum": 1 }
                            elide: Text.ElideRight
                        }
                        Text {
                            visible: cell.missing
                            anchors.top: cellText.bottom
                            anchors.topMargin: 1
                            textFormat: Text.PlainText
                            text: qsTr("File not found")
                            color: Theme.textFaint
                            font.pixelSize: Theme.fontSm
                        }
                        ProgressBar {
                            visible: cell.modelData.key === "progress"
                            anchors.verticalCenter: parent.verticalCenter
                            x: cellText.x + cellText.width + 8
                            width: parent.width - x
                            value: rowItem.row.progress ?? 0
                        }
                    }
                }
            }
        }
    }

    // The bottom of the history card, with a note when the table is empty.
    Component {
        id: historyEnd

        Item {
            width: ListView.view.width
            height: bottom.height + 48

            Item {
                id: bottom
                x: page.margin
                width: page.contentWidth
                height: stats.rows.count === 0 ? 96 : 12
                clip: true
                Rectangle {
                    y: -20
                    width: parent.width
                    height: parent.height + 20
                    radius: Theme.radiusLg
                    color: Theme.surface
                    border.width: 1
                    border.color: Theme.border
                }
                Text {
                    anchors.centerIn: parent
                    visible: stats.rows.count === 0
                    textFormat: Text.PlainText
                    text: qsTr("No sessions in %1").arg(page.currentRange.period)
                    color: Theme.textMuted
                    font.pixelSize: Theme.fontMd
                }
            }
        }
    }
}
