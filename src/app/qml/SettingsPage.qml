// SPDX-License-Identifier: GPL-3.0-or-later
// Settings: appearance, reading, and where Lectern keeps its data.
import QtQuick
import Lectern

Rectangle {
    id: page

    property bool active: false

    color: Theme.window

    component Group: Card {
        default property alias rows: column.data
        property string title
        width: parent.width
        height: column.implicitHeight + 28
        Column {
            id: column
            x: 20
            y: 14
            width: parent.width - 40
            spacing: 0
            SectionLabel {
                text: parent.parent.title
                bottomPadding: 6
            }
        }
    }
    component Row_: Item {
        property string title
        property string detail
        default property alias control: slot.data
        width: parent.width
        height: Math.max(52, labels.implicitHeight + 20)
        Column {
            id: labels
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - slot.width - 24
            spacing: 2
            Text {
                width: parent.width
                textFormat: Text.PlainText
                text: parent.parent.title
                color: Theme.text
                font.pixelSize: Theme.fontMd
                wrapMode: Text.Wrap
            }
            Text {
                width: parent.width
                visible: text !== ""
                textFormat: Text.PlainText
                text: parent.parent.detail
                color: Theme.textMuted
                font.pixelSize: Theme.fontSm
                lineHeight: 1.25
                wrapMode: Text.Wrap
            }
        }
        Row {
            id: slot
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
        }
    }

    Scroller {
        id: scroller
        anchors.fill: parent
        contentHeight: content.height + 80

        Column {
            id: content
            x: Math.round((scroller.width - width) / 2)
            y: 40
            width: Math.min(720, scroller.width - 64)
            spacing: 20

            Text {
                textFormat: Text.PlainText
                text: qsTr("Settings")
                color: Theme.text
                font.pixelSize: Theme.font2xl
                font.letterSpacing: -0.4
                font.weight: Font.DemiBold
            }

            Group {
                title: qsTr("Appearance")
                Row_ {
                    title: qsTr("Theme")
                    detail: qsTr("Sepia is easy on the eyes for long sessions. High contrast uses pure black and white.")
                    Segmented {
                        objectName: "settings-theme"
                        value: App.theme
                        options: [
                            { value: "system", text: qsTr("System") },
                            { value: "light", text: qsTr("Light") },
                            { value: "dark", text: qsTr("Dark") },
                            { value: "sepia", text: qsTr("Sepia") },
                            { value: "contrast", text: qsTr("Contrast") }
                        ]
                        onActivated: value => App.theme = value
                    }
                }
                Divider { width: parent.width }
                Row_ {
                    title: qsTr("Recolour pages to match the theme")
                    detail: qsTr("In dark mode the paper turns dark and the text light, while photographs keep their colours.")
                    Switch {
                        objectName: "settings-recolor"
                        checked: App.recolorPages
                        onToggled: App.recolorPages = checked
                    }
                }
            }

            Group {
                title: qsTr("Reading")
                Row_ {
                    title: qsTr("Open the sidebar with each document")
                    Switch {
                        checked: App.setting("sidebarOpen", false)
                        onToggled: App.setSetting("sidebarOpen", checked)
                    }
                }
                Divider { width: parent.width }
                Row_ {
                    title: qsTr("Restore tabs when Lectern starts")
                    detail: qsTr("Your place and zoom in each document are always kept.")
                    Switch {
                        checked: App.setting("restoreTabs", true)
                        onToggled: App.setSetting("restoreTabs", checked)
                    }
                }
            }

            Group {
                title: qsTr("Annotations")
                Row_ {
                    title: qsTr("Name on your annotations")
                    detail: qsTr("Written into the PDF with each highlight and note, where other readers can see it. Leave it empty to stay unnamed.")
                    TextField {
                        objectName: "settings-author"
                        width: 200
                        placeholderText: qsTr("No name")
                        text: App.setting("annotationAuthor", "")
                        onEditingFinished: App.setSetting("annotationAuthor", text.trim())
                    }
                }
            }

            Group {
                title: qsTr("Your data")
                Row_ {
                    title: qsTr("Library, reading history and flashcards")
                    detail: App.dataDirectory()
                    Button {
                        text: qsTr("Open folder")
                        iconName: "folder-open"
                        onClicked: App.openExternally(App.dataDirectory())
                    }
                }
                Divider { width: parent.width }
                Row_ {
                    title: qsTr("Highlights, drawings and notes")
                    detail: qsTr("Saved inside each PDF as standard annotations, so other readers show them too. Lectern keeps one backup of a file before it first changes it.")
                }
            }

            Group {
                title: qsTr("About")
                Row_ {
                    title: qsTr("Lectern %1").arg(App.version)
                    detail: qsTr("A PDF reader for deep reading. Free software under the GNU General Public License, version 3 or later.")
                }
            }
        }
    }
}
