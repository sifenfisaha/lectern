// SPDX-License-Identifier: GPL-3.0-or-later
// The main window: the rail, the tab strip, and the page of each open tab.
import QtQuick
import QtQuick.Dialogs
import Lectern

Window {
    id: window

    property string currentTitle
    property string currentKind
    readonly property bool chromeHidden: App.focusMode

    width: 1360
    height: 900
    minimumWidth: 780
    minimumHeight: 520
    visible: true
    color: Theme.window
    title: currentTitle !== "" ? currentTitle + " – Lectern" : "Lectern"
    visibility: App.focusMode ? Window.FullScreen : Window.AutomaticVisibility

    /// The file a page of each kind lives in. Feature pages are missing from builds without them.
    function pageUrl(kind) {
        switch (kind) {
        case "document": return Qt.resolvedUrl("DocumentPage.qml")
        case "home": return Qt.resolvedUrl("LibraryPage.qml")
        case "settings": return Qt.resolvedUrl("SettingsPage.qml")
        case "stats": return App.featureUrl("features/stats/StatsPage.qml")
        case "flashcards": return App.featureUrl("features/flashcards/FlashcardsPage.qml")
        case "graph": return App.featureUrl("features/graph/GraphPage.qml")
        case "plugins": return App.featureUrl("features/plugins/PluginsPage.qml")
        case "mindmap": return App.featureUrl("features/mindmap/MindMapPage.qml")
        case "compare": return App.featureUrl("features/compare/ComparePage.qml")
        }
        return ""
    }

    function chooseFiles() {
        openDialog.open()
    }

    Component.onCompleted: App.start()

    Rail {
        id: rail
        objectName: "rail"
        height: parent.height
        x: window.chromeHidden ? -width : 0
        currentKind: window.currentKind
        Behavior on x { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
    }

    TabStrip {
        id: strip
        objectName: "tab-strip"
        anchors.left: rail.right
        anchors.right: parent.right
        y: window.chromeHidden ? -height : 0
        onOpenRequested: window.chooseFiles()
        onPaletteRequested: palette.open()
        Behavior on y { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
    }

    Item {
        id: stage
        anchors.left: rail.right
        anchors.right: parent.right
        anchors.top: strip.bottom
        anchors.bottom: parent.bottom

        Repeater {
            model: App.tabs

            Loader {
                id: page
                required property int index
                required property int key
                required property string kind
                required property string title
                required property var session
                required property var second
                readonly property bool current: index === App.currentTab

                anchors.fill: parent
                visible: current
                asynchronous: false

                Component.onCompleted: {
                    const url = window.pageUrl(kind)
                    if (url.toString() === "") {
                        setSource(Qt.resolvedUrl("MissingPage.qml"), { kind: kind })
                    } else if (kind === "document" || kind === "mindmap") {
                        setSource(url, { session: session })
                    } else if (kind === "compare") {
                        setSource(url, { session: session, second: second })
                    } else {
                        setSource(url)
                    }
                }
                onStatusChanged: {
                    if (status === Loader.Error)
                        setSource(Qt.resolvedUrl("MissingPage.qml"),
                                  { kind: kind, problem: qsTr("The page could not be loaded. Run Lectern from a terminal to see why.") })
                }

                // A page that declares `active` learns when it is in front, to pause work behind.
                Binding {
                    target: page.item
                    property: "active"
                    value: page.current
                    when: page.item !== null && page.item.hasOwnProperty("active")
                }
                Binding {
                    target: window
                    property: "currentTitle"
                    value: page.title
                    when: page.current
                }
                Binding {
                    target: window
                    property: "currentKind"
                    value: page.kind
                    when: page.current
                }
            }
        }
    }

    // Features that work across pages mount here: each is a file its feature folder provides.
    Repeater {
        model: ["features/flashcards/CardComposer.qml", "features/plugins/PluginService.qml"]
        Loader {
            required property string modelData
            anchors.fill: parent
            source: App.featureUrl(modelData)
        }
    }

    CommandPalette {
        id: palette
        onChooseFilesRequested: window.chooseFiles()
    }

    // Leaving focus mode has to be discoverable: a hint shows on entering it.
    Rectangle {
        id: focusHint
        anchors.horizontalCenter: parent.horizontalCenter
        y: 16
        width: focusHintRow.implicitWidth + 24
        height: 34
        radius: 17
        color: Theme.tip
        opacity: 0
        visible: opacity > 0
        Row {
            id: focusHintRow
            anchors.centerIn: parent
            spacing: 8
            Text {
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: qsTr("Focus mode. Press")
                color: Theme.tipText
                font.pixelSize: Theme.fontSm
            }
            Kbd { anchors.verticalCenter: parent.verticalCenter; text: "Esc" }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: qsTr("to leave")
                color: Theme.tipText
                font.pixelSize: Theme.fontSm
            }
        }
        SequentialAnimation {
            id: focusHintAnimation
            NumberAnimation { target: focusHint; property: "opacity"; to: 1; duration: Theme.normal }
            PauseAnimation { duration: 2600 }
            NumberAnimation { target: focusHint; property: "opacity"; to: 0; duration: 400 }
        }
        Connections {
            target: App
            function onFocusModeChanged() {
                if (App.focusMode) {
                    focusHintAnimation.restart()
                } else {
                    focusHintAnimation.stop()
                    focusHint.opacity = 0
                }
            }
        }
    }

    DropArea {
        id: dropArea
        anchors.fill: parent
        keys: ["text/uri-list"]
        onDropped: drop => {
            for (const url of drop.urls)
                App.openFile(url)
        }
        Rectangle {
            anchors.fill: parent
            anchors.margins: 10
            visible: dropArea.containsDrag
            radius: Theme.radiusXl
            color: Theme.accentSoft
            opacity: 0.92
            border.width: 2
            border.color: Theme.accent
            EmptyState {
                anchors.centerIn: parent
                iconName: "file-arrow-down"
                title: qsTr("Drop to open")
            }
        }
    }

    ToastHost {
        anchors.fill: parent
    }

    FileDialog {
        id: openDialog
        title: qsTr("Open PDF files")
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("PDF files (*.pdf)"), qsTr("All files (*)")]
        onAccepted: {
            for (const file of selectedFiles)
                App.openFile(file)
        }
    }

    Shortcut { sequence: "Ctrl+O"; onActivated: window.chooseFiles() }
    Shortcut { sequence: "Ctrl+W"; onActivated: App.closeTab(App.currentTab) }
    Shortcut { sequence: "Ctrl+K"; onActivated: palette.open() }
    Shortcut { sequence: "Ctrl+Shift+P"; onActivated: palette.open() }
    Shortcut { sequence: "Ctrl+,"; onActivated: App.openPage("settings") }
    Shortcut { sequence: "F11"; onActivated: App.focusMode = !App.focusMode }
    Shortcut { sequence: "Escape"; enabled: App.focusMode; onActivated: App.focusMode = false }
    Shortcut { sequence: "Ctrl+Tab"; onActivated: App.currentTab = (App.currentTab + 1) % App.tabs.count }
    Shortcut { sequence: "Ctrl+Shift+Tab"; onActivated: App.currentTab = (App.currentTab + App.tabs.count - 1) % App.tabs.count }
    Shortcut { sequence: "Ctrl+PgDown"; onActivated: App.currentTab = (App.currentTab + 1) % App.tabs.count }
    Shortcut { sequence: "Ctrl+PgUp"; onActivated: App.currentTab = (App.currentTab + App.tabs.count - 1) % App.tabs.count }
    Repeater {
        model: 9
        Item {
            id: tabKey
            required property int index
            // A Shortcut is not an Item and has no parent to ask, so the slot is named.
            Shortcut {
                sequence: "Alt+" + (tabKey.index + 1)
                onActivated: {
                    if (tabKey.index < App.tabs.count)
                        App.currentTab = tabKey.index
                }
            }
        }
    }

    Loader {
        active: Driver.active
        source: Driver.scenario
        onLoaded: driveRunner.start(item)
        onStatusChanged: {
            if (status === Loader.Error) {
                Driver.check(false, "the scenario file did not load")
                Driver.finish()
            }
        }
    }
    DriveRunner {
        id: driveRunner
    }
}
