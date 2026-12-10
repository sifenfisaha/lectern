// SPDX-License-Identifier: GPL-3.0-or-later
// Reading stats: the empty screen, reading time recorded live, then a library seeded with ten
// weeks of reading, in every range and theme.
import QtQuick
import Lectern

QtObject {
    id: scenario

    property var view: null
    property var page: null
    property var choiceIndex: -1
    property real scrollRoom: 0
    property real scrollStart: 0
    readonly property string seeder: {
        const app = Qt.application.arguments[0]
        return app.substring(0, app.lastIndexOf("/") + 1) + "lectern-stats-seed"
    }

    /// Seconds in a duration as the app writes it: "1 h 5 min", "12 min", "40 s".
    function seconds(text) {
        const part = (unit) => {
            const match = new RegExp("(\\d+) " + unit + "\\b").exec(text)
            return match ? parseInt(match[1]) : 0
        }
        return part("h") * 3600 + part("min") * 60 + part("s")
    }
    /// Moves the page until `item` is inside the window.
    function show(item) {
        const list = Driver.find("stats-list")
        const top = item.mapToItem(list, 0, 0).y
        const bottom = top + item.height
        if (top < 8)
            list.contentY += top - 8
        else if (bottom > list.height - 8)
            list.contentY += Math.min(top - 8, bottom - list.height + 8)
    }
    /// Clicks a control of the page by name, scrolling to it first.
    function press(name) {
        const item = Driver.find(name)
        if (item === null) {
            Driver.check(false, "press: nothing visible is named " + name)
            return
        }
        show(item)
        Driver.clickItem(item)
    }
    function hoverPage(index) {
        const chart = Driver.find("stats-page-chart")
        show(chart)
        const point = chart.pointOf(index)
        const at = Driver.at(chart, point.x, point.y)
        Driver.move(at.x, at.y)
    }
    function hoverLastBar() {
        const plot = Driver.find("stats-time-plot")
        const chart = Driver.find("stats-time-chart")
        show(chart)
        const at = Driver.at(plot, plot.width - chart.slot / 2, plot.height - 4)
        Driver.move(at.x, at.y)
    }
    /// The history row with this title. The list is walked until the row is on screen: in a short
    /// window the history starts below the charts.
    function row(title) {
        const list = Driver.find("stats-list")
        for (let i = -1; i < list.count; ++i) {
            if (i >= 0)
                list.positionViewAtIndex(i, ListView.Contain)
            for (const item of Driver.findAll("stats-row")) {
                if (item.row.title === title) {
                    show(item)
                    return item
                }
            }
        }
        return null
    }
    function currentKind() {
        return App.tabs.get(App.currentTab).kind
    }

    property var steps: [
        // Nothing read yet.
        () => { Driver.clickName("rail-stats") },
        () => () => Driver.find("stats-empty") !== null,
        () => 300,
        () => {
            Driver.check(Driver.find("stats-list") === null, "with nothing read, the dashboard is replaced by the empty state")
            Driver.shot("stats-0-empty")
        },

        // Live: page 3 of book.pdf stays in front for five seconds.
        () => { App.openFile(Driver.fixture("book.pdf"), 2) },
        () => () => {
            view = Driver.find("pdf-view")
            return view && view.pageCount > 0 && view.currentPage === 2
        },
        () => 5500,
        () => { Driver.clickName("rail-stats") },
        () => () => Driver.find("stats-page-chart") !== null,
        () => 1000,
        () => {
            page = Driver.find("stats-page")
            const time = Driver.find("stats-tile-time")
            Driver.check(seconds(time.value) >= 3, "the time tile counts the live reading, shows " + time.value)
            Driver.check(page.stats.focus.title === "The Lectern Handbook",
                         "time per page charts the book just read, got " + page.stats.focus.title)
            hoverPage(2)
        },
        () => 300,
        () => {
            const tip = Driver.find("stats-page-tip")
            Driver.check(tip !== null && tip.title === "Page 3", "hovering the third bar names page 3, got " + (tip ? tip.title : "no tip"))
            Driver.check(tip !== null && seconds(tip.detail) >= 3, "page 3 shows at least 3 seconds, got " + (tip ? tip.detail : ""))
            Driver.shot("stats-1-live")
        },
        () => { press("stats-history-documents") },
        () => 300,
        () => {
            const book = row("The Lectern Handbook")
            Driver.check(book !== null && book.row.seconds >= 3 && seconds(page.cellText(book.row, "seconds")) >= 3,
                         "the documents table shows at least 3 seconds for the book, got " + (book ? page.cellText(book.row, "seconds") : "no row"))
        },
        () => { press("stats-history-sessions") },

        // A seeded library, written while the app runs.
        () => {
            const out = Driver.run(scenario.seeder, [App.dataDirectory() + "/lectern.db", Driver.fixture("")])
            Driver.check(/^seeded \d+ readings in \d+ sessions/.test(out), "the seeder filled the library: " + out.trim())
        },
        () => { App.openPage("home") },
        () => 300,
        () => { Driver.clickName("rail-stats") },
        // The pointer leaves the rail, so its tooltip is gone from the screenshots.
        () => { Driver.move(200, 520); return 600 },
        () => {
            const summary = page.stats.summary
            Driver.check(page.stats.buckets.length === 7, "7 days give 7 bars, got " + page.stats.buckets.length)
            Driver.check(page.stats.documents.length === 7, "all 7 read documents are listed, got " + page.stats.documents.length)
            Driver.check(summary.streak >= 9, "the seeded streak runs through today, got " + summary.streak)
            Driver.check(summary.wordsPerMinute > 150 && summary.wordsPerMinute < 350, "speed is believable, got " + summary.wordsPerMinute)
            Driver.check(seconds(Driver.find("stats-tile-time").value) > 3600, "a week of seeded reading is over an hour")
            // The history is at the end of the page. Its rows must be inside the window there, the
            // last session among them: rows that exist off screen do not count.
            const list = Driver.find("stats-list")
            list.positionViewAtEnd()
            const shown = Driver.findAll("stats-row").filter(item => {
                const top = item.mapToItem(list, 0, 0).y
                return top >= -1 && top + item.height <= list.height + 1
            })
            const lastRow = list.itemAtIndex(list.count - 1)
            Driver.check(list.count > 3 && shown.length >= 3 && shown.includes(lastRow)
                         && shown.every(item => item.row.title !== "" && item.height > 0),
                         "the history lists the week's sessions: " + list.count + " rows, " + shown.length
                         + " inside the window at the end of the page, the last session among them")
            list.positionViewAtBeginning()
            let total = 0
            const runs = 10
            const started = Date.now()
            for (let i = 0; i < runs; ++i)
                page.stats.refresh()
            total = Date.now() - started
            Driver.note("one refresh of the seeded library takes " + (total / runs).toFixed(1) + " ms")
            Driver.shot("stats-2-week-light")
        },
        // A page longer than its window scrolls with the wheel, the same distance for every notch.
        // This list has sections and rows of two heights, which cuts Qt's own wheel movement short.
        () => {
            const list = Driver.find("stats-list")
            scrollStart = list.contentY - list.originY
            scrollRoom = list.contentHeight - list.height
            const at = Driver.at(list, list.width / 2, list.height / 2)
            Driver.wheel(at.x, at.y, -3)
        },
        () => 500,
        () => {
            const list = Driver.find("stats-list")
            const moved = list.contentY - list.originY - scrollStart
            const notch = 24 * Qt.styleHints.wheelScrollLines
            if (scrollRoom > 3 * notch)
                Driver.check(Math.abs(moved - 3 * notch) < 1.5, "three notches of the wheel move the page " + 3 * notch + " px, got " + moved.toFixed(1))
            else
                Driver.check(moved <= Math.max(0, scrollRoom) + 1, "a page with " + Math.round(scrollRoom) + " px to go stops at its end, moved " + moved.toFixed(1))
            list.positionViewAtBeginning()
        },
        () => { press("stats-range-month") },
        () => 400,
        () => {
            Driver.check(page.stats.buckets.length === 30, "30 days give 30 bars, got " + page.stats.buckets.length)
            Driver.check(page.stats.buckets[29].current && page.stats.buckets[29].label === "Today", "the last bar is today")
            hoverLastBar()
        },
        () => 300,
        () => {
            const tip = Driver.find("stats-time-tip")
            Driver.check(tip !== null && tip.title === "Today", "hovering the last bar shows today, got " + (tip ? tip.title : "no tip"))
            Driver.shot("stats-3-month-hover")
        },
        () => { press("stats-range-quarter") },
        () => 400,
        () => {
            Driver.check(page.stats.weekly && page.stats.buckets.length === 12, "12 weeks give 12 weekly bars")
            Driver.shot("stats-4-quarter")
        },
        () => { press("stats-range-year") },
        () => 400,
        () => {
            Driver.check(page.stats.weekly && page.stats.buckets.length === 52, "a year gives 52 weekly bars")
            Driver.shot("stats-5-year")
        },
        () => { press("stats-range-week") },

        // One document: the long one, whose pages share bars.
        () => {
            const filter = Driver.find("stats-document")
            choiceIndex = filter.choices.findIndex(choice => choice.title === "Collected Lectures on Reading")
            Driver.check(choiceIndex > 0, "the filter offers the long book")
            press("stats-document")
        },
        () => 300,
        () => {
            for (let i = 0; i < choiceIndex; ++i)
                Driver.key("Down")
            Driver.key("Return")
        },
        () => 500,
        () => {
            const chart = Driver.find("stats-page-chart")
            Driver.check(page.stats.document !== 0 && page.stats.focus.pageCount === 3008, "the filter charts the 3008-page book")
            Driver.check(chart.perBar > 1 && chart.bars.length <= chart.width / 3, "a long book shares bars, " + chart.perBar + " pages each")
            hoverPage(400)
        },
        () => 300,
        () => {
            const tip = Driver.find("stats-page-tip")
            Driver.check(tip !== null && /^Pages \d+ to \d+$/.test(tip.title), "a shared bar names its pages, got " + (tip ? tip.title : "no tip"))
            Driver.shot("stats-6-document-light")
        },
        () => { App.theme = "dark" },
        () => 600,
        () => { Driver.shot("stats-7-document-dark") },
        () => { press("stats-document") },
        () => 300,
        () => {
            for (let i = 0; i < choiceIndex; ++i)
                Driver.key("Up")
            Driver.key("Return")
        },
        () => 500,
        () => {
            Driver.check(page.stats.document === 0, "the filter goes back to every document")
            Driver.shot("stats-8-week-dark")
        },
        () => { App.theme = "contrast" },
        () => 600,
        () => { Driver.shot("stats-9-contrast") },
        () => { App.theme = "sepia" },
        () => 600,
        () => { Driver.shot("stats-10-sepia") },
        () => { App.theme = "light" },
        () => 400,

        // The history, further down: the wheel scrolls the page until its end.
        () => () => {
            const list = Driver.find("stats-list")
            if (list.atYEnd)
                return true
            const at = Driver.center(list)
            Driver.wheel(at.x, at.y, -3)
            return false
        },
        () => 500,
        () => {
            Driver.check(Driver.find("stats-history-pinned") !== null, "the history heading stays pinned above its rows")
            Driver.shot("stats-11-sessions")
        },
        () => { press("stats-history-pinned-documents") },
        () => 400,
        () => {
            const lectures = row("Collected Lectures on Reading")
            Driver.check(lectures !== null && lectures.row.progress > 0, "the documents table shows the long book's progress")
            Driver.shot("stats-12-documents")
        },

        // Clicking a document opens it.
        () => { Driver.clickItem(row("Spaced Repetition")) },
        () => () => currentKind() === "document" && App.activeSession && App.activeSession.path.endsWith("Spaced-Repetition.pdf"),
        () => {
            Driver.check(currentKind() === "document" && App.activeSession.path.endsWith("Spaced-Repetition.pdf"),
                         "clicking a document row opens that document")
        },

        // Clicking a page bar opens that page.
        () => { Driver.clickName("rail-stats") },
        () => 400,
        () => {
            Driver.find("stats-list").positionViewAtBeginning()
            Driver.check(page.stats.focus.title === "Spaced Repetition" || page.stats.focus.title === "The Lectern Handbook",
                         "time per page follows the latest document")
        },
        () => { press("stats-document") },
        () => 300,
        () => {
            const filter = Driver.find("stats-document")
            const book = filter.choices.findIndex(choice => choice.title === "The Lectern Handbook")
            for (let i = 0; i < book; ++i)
                Driver.key("Down")
            Driver.key("Return")
        },
        () => 500,
        () => {
            hoverPage(5)
        },
        () => 300,
        () => {
            const tip = Driver.find("stats-page-tip")
            Driver.check(tip !== null && tip.title === "Page 6", "the book's sixth bar is page 6")
            const chart = Driver.find("stats-page-chart")
            const point = chart.pointOf(5)
            const at = Driver.at(chart, point.x, point.y)
            Driver.click(at.x, at.y)
        },
        () => () => {
            view = Driver.find("pdf-view")
            return currentKind() === "document" && App.activeSession && App.activeSession.path.endsWith("book.pdf")
                && view && view.currentPage === 5
        },
        () => {
            Driver.check(App.activeSession.path.endsWith("book.pdf") && view.currentPage === 5,
                         "clicking page 6 in the chart opens the book at page 6")
        }
    ]
}
