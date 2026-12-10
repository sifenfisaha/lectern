// SPDX-License-Identifier: GPL-3.0-or-later
// Signs the document into a new file: who signs, how the signature shows, and where the signed
// copy goes. The original file is never changed.
import QtQuick
import QtQuick.Dialogs
import QtQuick.Templates as T
import Lectern

Dialog {
    id: dialog
    objectName: "sign-dialog"

    required property DocumentSession session
    required property PdfView view
    required property SigningController signing

    /// The nickname of the identity that signs.
    property string identity: ""
    /// True while the new-identity form is open.
    property bool creating: false
    property bool stamped: String(App.setting("docpanels.stamped", "true")) !== "false"
    property string corner: App.setting("docpanels.corner", "bottom-right")
    property int stampPage: 0
    property string outputPath: ""

    readonly property var chosen: {
        for (const candidate of signing.identities) {
            if (candidate.nickname === identity)
                return candidate
        }
        return null
    }
    readonly property bool working: signing.busy
    readonly property bool signingNow: signing.phase === SigningController.Signing
    readonly property string outputProblem: session && outputPath !== "" ? signing.outputProblem(session, outputPath) : ""
    readonly property bool canSign: !working && !creating && chosen !== null && outputPath !== "" && outputProblem === ""
    // pageCount is read so the binding runs again once a document still opening is ready.
    readonly property var stamp: session && session.pageCount > 0 ? signing.stampGeometry(session, stampPage, corner) : ({})
    readonly property var cornerNames: ({
        "top-left": qsTr("top left"), "top-right": qsTr("top right"),
        "bottom-left": qsTr("bottom left"), "bottom-right": qsTr("bottom right")
    })

    component Field: Column {
        property string label
        default property alias field: slot.data
        spacing: 4
        Text {
            textFormat: Text.PlainText
            text: parent.label
            color: Theme.textMuted
            font.pixelSize: Theme.fontSm
        }
        Item {
            id: slot
            width: parent.width
            height: Theme.control
        }
    }

    function initials(name) {
        const words = name.trim().split(/\s+/).filter(word => word !== "")
        if (words.length === 0)
            return "?"
        return (words[0][0] + (words.length > 1 ? words[words.length - 1][0] : "")).toUpperCase()
    }

    function startCreating() {
        signing.clearError()
        creating = true
        nameField.forceActiveFocus()
    }

    function createIdentity() {
        if (working || nameField.text.trim() === "")
            return
        signing.createIdentity(nameField.text, emailField.text, organizationField.text)
    }

    function submit() {
        if (creating) {
            createIdentity()
            return
        }
        if (!canSign)
            return
        App.setSetting("docpanels.identity", identity)
        App.setSetting("docpanels.stamped", stamped ? "true" : "false")
        App.setSetting("docpanels.corner", corner)
        signing.sign(session, {
            identity: identity,
            outputPath: outputPath,
            page: stampPage,
            corner: stamped ? corner : "",
            reason: reasonField.text,
            location: placeField.text
        })
    }

    title: session ? qsTr("Sign “%1”").arg(session.fileName) : ""
    bodyWidth: 460
    closePolicy: signingNow ? T.Popup.NoAutoClose : T.Popup.CloseOnEscape

    onAboutToShow: {
        signing.clearError()
        creating = false
        stampPage = view ? Math.max(0, view.currentPage) : 0
        outputPath = signing.defaultOutputPath(session)
        reasonField.text = ""
        placeField.text = ""
        signing.loadIdentities()
        body.forceActiveFocus()
    }

    Connections {
        target: dialog.signing
        function onIdentitiesChanged() {
            const list = dialog.signing.identities
            if (list.length === 0) {
                dialog.creating = true
                nameField.forceActiveFocus()
                return
            }
            if (!list.some(candidate => candidate.nickname === dialog.identity)) {
                const remembered = App.setting("docpanels.identity", "")
                dialog.identity = list.some(candidate => candidate.nickname === remembered) ? remembered : list[0].nickname
            }
        }
        function onIdentityCreated(nickname) {
            dialog.identity = nickname
            dialog.creating = false
            nameField.text = ""
            emailField.text = ""
            organizationField.text = ""
            body.forceActiveFocus()
        }
    }

    FocusScope {
        id: body
        width: parent.width
        height: content.implicitHeight
        focus: true
        Keys.onReturnPressed: dialog.submit()
        Keys.onEnterPressed: dialog.submit()

        Column {
            id: content
            width: parent.width
            spacing: 18

            // ---- Who signs ----
            Column {
                width: parent.width
                spacing: 8

                SectionLabel { text: qsTr("Sign as") }

                Row {
                    visible: !dialog.signing.identitiesLoaded && dialog.signing.phase === SigningController.Loading
                    spacing: 8
                    Spinner { size: 14; anchors.verticalCenter: parent.verticalCenter }
                    Text {
                        textFormat: Text.PlainText
                        text: qsTr("Looking for your identities…")
                        color: Theme.textMuted
                        font.pixelSize: Theme.fontSm
                    }
                }
                Text {
                    visible: dialog.signing.phase === SigningController.LoadFailed
                    width: parent.width
                    textFormat: Text.PlainText
                    text: dialog.signing.error
                    color: Theme.danger
                    font.pixelSize: Theme.fontSm
                    wrapMode: Text.Wrap
                }

                Column {
                    id: identityList
                    visible: !dialog.creating && dialog.signing.identities.length > 0
                    width: parent.width
                    spacing: 6
                    Repeater {
                        model: dialog.signing.identities
                        delegate: T.AbstractButton {
                            id: choice
                            required property var modelData
                            required property int index
                            readonly property bool current: modelData.nickname === dialog.identity

                            objectName: "sign-identity-" + index
                            width: identityList.width
                            height: 52
                            hoverEnabled: true
                            focusPolicy: Qt.StrongFocus
                            onClicked: dialog.identity = modelData.nickname

                            background: Rectangle {
                                radius: Theme.radius
                                color: choice.current ? Theme.accentSoft : choice.hovered ? Theme.hover : "transparent"
                                border.width: choice.current ? 1.5 : 1
                                border.color: choice.current ? Theme.accent : Theme.border
                                Behavior on color { ColorAnimation { duration: Theme.fast } }
                                FocusRing { visible: choice.visualFocus }
                            }
                            contentItem: Item {
                                Rectangle {
                                    id: avatar
                                    x: 12
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 30
                                    height: 30
                                    radius: 15
                                    color: choice.current ? Theme.accent : Theme.sunken
                                    Text {
                                        anchors.centerIn: parent
                                        textFormat: Text.PlainText
                                        text: dialog.initials(choice.modelData.commonName)
                                        color: choice.current ? Theme.accentText : Theme.textMuted
                                        font.pixelSize: Theme.fontSm
                                        font.weight: Font.DemiBold
                                    }
                                }
                                Column {
                                    anchors.left: avatar.right
                                    anchors.leftMargin: 12
                                    anchors.right: tick.left
                                    anchors.rightMargin: 8
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 2
                                    Text {
                                        width: parent.width
                                        textFormat: Text.PlainText
                                        text: choice.modelData.commonName
                                        color: Theme.text
                                        font.pixelSize: Theme.fontMd
                                        font.weight: Font.Medium
                                        elide: Text.ElideRight
                                    }
                                    Text {
                                        width: parent.width
                                        textFormat: Text.PlainText
                                        text: [choice.modelData.email,
                                               choice.modelData.selfSigned ? qsTr("Self-signed") : qsTr("Issued by %1").arg(choice.modelData.issuer),
                                               choice.modelData.expired ? qsTr("Expired") : qsTr("Valid until %1").arg(choice.modelData.validUntil)]
                                            .filter(part => part !== "").join(" · ")
                                        color: choice.modelData.expired ? Theme.danger : Theme.textMuted
                                        font.pixelSize: Theme.fontSm
                                        elide: Text.ElideRight
                                    }
                                }
                                Icon {
                                    id: tick
                                    anchors.right: parent.right
                                    anchors.rightMargin: 12
                                    anchors.verticalCenter: parent.verticalCenter
                                    name: "check-circle"
                                    filled: true
                                    size: 18
                                    color: Theme.accent
                                    opacity: choice.current ? 1 : 0
                                }
                            }
                        }
                    }
                }

                Button {
                    objectName: "sign-new-identity"
                    visible: !dialog.creating && dialog.signing.identitiesLoaded
                    kind: "ghost"
                    leftPadding: 8
                    iconName: "user-plus"
                    text: qsTr("Create a new identity")
                    enabled: !dialog.working
                    onClicked: dialog.startCreating()
                }

                // The new-identity form.
                Column {
                    objectName: "sign-identity-form"
                    visible: dialog.creating
                    width: parent.width
                    spacing: 10

                    Text {
                        visible: dialog.signing.identities.length === 0
                        width: parent.width
                        textFormat: Text.PlainText
                        text: qsTr("Create an identity to sign with. It holds your name and a private key that never leaves this computer.")
                        color: Theme.textMuted
                        font.pixelSize: Theme.fontSm
                        lineHeight: 1.3
                        wrapMode: Text.Wrap
                    }

                    Field {
                        width: parent.width
                        label: qsTr("Full name")
                        TextField {
                            id: nameField
                            objectName: "sign-identity-name"
                            anchors.fill: parent
                            placeholderText: qsTr("As it should appear on your signature")
                            enabled: !dialog.working
                        }
                    }
                    Row {
                        width: parent.width
                        spacing: 8
                        Field {
                            width: (parent.width - 8) / 2
                            label: qsTr("Email (optional)")
                            TextField {
                                id: emailField
                                objectName: "sign-identity-email"
                                anchors.fill: parent
                                placeholderText: qsTr("name@example.com")
                                enabled: !dialog.working
                            }
                        }
                        Field {
                            width: (parent.width - 8) / 2
                            label: qsTr("Organisation (optional)")
                            TextField {
                                id: organizationField
                                objectName: "sign-identity-organization"
                                anchors.fill: parent
                                placeholderText: qsTr("Company or school")
                                enabled: !dialog.working
                            }
                        }
                    }
                    Text {
                        objectName: "sign-identity-error"
                        visible: dialog.signing.phase === SigningController.CreateFailed
                        width: parent.width
                        textFormat: Text.PlainText
                        text: dialog.signing.error
                        color: Theme.danger
                        font.pixelSize: Theme.fontSm
                        wrapMode: Text.Wrap
                    }
                    Item {
                        width: parent.width
                        height: Theme.control
                        Row {
                            visible: dialog.signing.phase === SigningController.Creating
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 8
                            Spinner { size: 14; anchors.verticalCenter: parent.verticalCenter }
                            Text {
                                textFormat: Text.PlainText
                                text: qsTr("Making your key. This takes a few seconds.")
                                color: Theme.textMuted
                                font.pixelSize: Theme.fontSm
                            }
                        }
                        Row {
                            anchors.right: parent.right
                            spacing: 8
                            Button {
                                visible: dialog.signing.identities.length > 0
                                text: qsTr("Cancel")
                                enabled: !dialog.working
                                onClicked: {
                                    dialog.creating = false
                                    dialog.signing.clearError()
                                }
                            }
                            Button {
                                objectName: "sign-identity-create"
                                kind: "primary"
                                text: qsTr("Create identity")
                                enabled: !dialog.working && nameField.text.trim() !== ""
                                onClicked: dialog.createIdentity()
                            }
                        }
                    }
                }

                // What a self-signed identity means for whoever gets the file.
                Rectangle {
                    objectName: "sign-self-signed-note"
                    visible: !dialog.creating && dialog.chosen !== null && dialog.chosen.selfSigned
                    width: parent.width
                    height: note.implicitHeight + 24
                    radius: Theme.radius
                    color: Theme.sunken
                    Icon {
                        id: noteIcon
                        x: 12
                        y: 13
                        name: "info"
                        size: 16
                        color: Theme.accent
                    }
                    Column {
                        id: note
                        anchors.left: noteIcon.right
                        anchors.leftMargin: 10
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        y: 12
                        spacing: 6
                        Text {
                            width: parent.width
                            textFormat: Text.PlainText
                            text: qsTr("Whoever receives the file will see that it has not changed since you signed it, but not that it was you, until they add your certificate to the ones they trust.")
                            color: Theme.text
                            font.pixelSize: Theme.fontSm
                            lineHeight: 1.3
                            wrapMode: Text.Wrap
                        }
                        Button {
                            objectName: "sign-export-certificate"
                            implicitHeight: 26
                            leftPadding: 8
                            rightPadding: 8
                            iconName: dialog.signing.phase === SigningController.Exporting ? "circle-notch" : "export"
                            text: qsTr("Export certificate…")
                            enabled: !dialog.working
                            onClicked: {
                                certificateDialog.selectedFile = dialog.signing.certificateUrl(dialog.identity)
                                certificateDialog.open()
                            }
                        }
                    }
                }
            }

            // ---- How it shows ----
            Column {
                width: parent.width
                spacing: 10

                SectionLabel { text: qsTr("Appearance") }
                Segmented {
                    objectName: "sign-appearance"
                    value: dialog.stamped ? "stamp" : "invisible"
                    options: [
                        { value: "stamp", icon: "stamp", text: qsTr("Stamp on page %1").arg(dialog.stampPage + 1) },
                        { value: "invisible", icon: "eye-slash", text: qsTr("Invisible") }
                    ]
                    onActivated: value => dialog.stamped = value === "stamp"
                }

                Row {
                    visible: dialog.stamped && dialog.stamp.pageWidth !== undefined
                    width: parent.width
                    spacing: 16

                    // The page in front, with the stamp where it will go. A click on a quarter
                    // of the page moves the stamp to that corner.
                    Item {
                        id: pagePreview
                        readonly property real factor: dialog.stamp.pageWidth
                            ? Math.min(150 / dialog.stamp.pageWidth, 170 / dialog.stamp.pageHeight) : 1
                        width: Math.round((dialog.stamp.pageWidth ?? 0) * factor)
                        height: Math.round((dialog.stamp.pageHeight ?? 0) * factor)

                        Rectangle {
                            anchors.fill: parent
                            color: Theme.pagePaper
                            radius: 2
                            border.width: 1
                            border.color: Theme.borderStrong
                            Image {
                                objectName: "sign-page-picture"
                                anchors.fill: parent
                                anchors.margins: 1
                                // The same source App.thumbnail gives, built here because its chained
                                // arg() turns each "%2F" of the path into the page number.
                                source: dialog.session && dialog.visible
                                        ? "image://thumbnails/" + encodeURIComponent(dialog.session.path) + "?page=" + dialog.stampPage : ""
                                sourceSize.width: 300
                                fillMode: Image.Stretch
                                asynchronous: true
                                opacity: status === Image.Ready ? (Theme.dark && App.recolorPages ? 0.82 : 1) : 0
                                Behavior on opacity { NumberAnimation { duration: Theme.normal } }
                            }
                        }
                        Rectangle {
                            objectName: "sign-stamp-preview"
                            x: (dialog.stamp.x ?? 0) * pagePreview.factor
                            y: (dialog.stamp.y ?? 0) * pagePreview.factor
                            width: (dialog.stamp.width ?? 0) * pagePreview.factor
                            height: (dialog.stamp.height ?? 0) * pagePreview.factor
                            radius: 2
                            color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.22)
                            border.width: 1.5
                            border.color: Theme.accent
                            Behavior on x { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
                            Behavior on y { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }
                            Icon {
                                anchors.centerIn: parent
                                name: "signature"
                                size: Math.min(parent.height - 2, 14)
                                color: Theme.accent
                            }
                        }
                        Repeater {
                            model: ["top-left", "top-right", "bottom-left", "bottom-right"]
                            delegate: T.AbstractButton {
                                id: quarter
                                required property string modelData
                                objectName: "sign-corner-" + modelData
                                x: modelData.endsWith("right") ? pagePreview.width / 2 : 0
                                y: modelData.startsWith("bottom") ? pagePreview.height / 2 : 0
                                width: pagePreview.width / 2
                                height: pagePreview.height / 2
                                hoverEnabled: true
                                focusPolicy: Qt.TabFocus
                                onClicked: dialog.corner = modelData
                                background: Rectangle {
                                    color: quarter.hovered && dialog.corner !== quarter.modelData ? Theme.hover : "transparent"
                                    FocusRing { visible: quarter.visualFocus }
                                }
                                HoverHandler { cursorShape: Qt.PointingHandCursor }
                            }
                        }
                    }
                    Column {
                        width: parent.width - pagePreview.width - parent.spacing
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        Text {
                            objectName: "sign-stamp-place"
                            width: parent.width
                            textFormat: Text.PlainText
                            text: qsTr("Page %1, %2").arg(dialog.stampPage + 1).arg(dialog.cornerNames[dialog.corner] ?? "")
                            color: Theme.text
                            font.pixelSize: Theme.fontMd
                            font.weight: Font.Medium
                        }
                        Text {
                            width: parent.width
                            textFormat: Text.PlainText
                            text: qsTr("Click a corner of the page to move the stamp. It shows your name and the date, and the reason and place when you give them.")
                            color: Theme.textMuted
                            font.pixelSize: Theme.fontSm
                            lineHeight: 1.3
                            wrapMode: Text.Wrap
                        }
                    }
                }
                Text {
                    visible: !dialog.stamped
                    width: parent.width
                    textFormat: Text.PlainText
                    text: qsTr("No page shows a mark. The signature is kept in the file, and readers that check signatures list it.")
                    color: Theme.textMuted
                    font.pixelSize: Theme.fontSm
                    lineHeight: 1.3
                    wrapMode: Text.Wrap
                }
            }

            // ---- Reason and place ----
            Row {
                width: parent.width
                spacing: 8
                Column {
                    width: (parent.width - 8) / 2
                    spacing: 4
                    Text {
                        textFormat: Text.PlainText
                        text: qsTr("Reason (optional)")
                        color: Theme.textMuted
                        font.pixelSize: Theme.fontSm
                    }
                    TextField {
                        id: reasonField
                        objectName: "sign-reason"
                        width: parent.width
                        placeholderText: qsTr("I approve this document")
                        enabled: !dialog.signingNow
                    }
                }
                Column {
                    width: (parent.width - 8) / 2
                    spacing: 4
                    Text {
                        textFormat: Text.PlainText
                        text: qsTr("Place (optional)")
                        color: Theme.textMuted
                        font.pixelSize: Theme.fontSm
                    }
                    TextField {
                        id: placeField
                        objectName: "sign-place"
                        width: parent.width
                        placeholderText: qsTr("City or office")
                        enabled: !dialog.signingNow
                    }
                }
            }

            // ---- Where the signed copy goes ----
            Column {
                width: parent.width
                spacing: 6
                SectionLabel { text: qsTr("Signed copy") }
                Item {
                    width: parent.width
                    height: Theme.control
                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: changeButton.left
                        anchors.rightMargin: 8
                        height: parent.height
                        radius: Theme.radius
                        color: Theme.sunken
                        border.width: 1
                        border.color: dialog.outputProblem !== "" ? Theme.danger : Theme.border
                        Icon {
                            id: pdfIcon
                            x: 9
                            anchors.verticalCenter: parent.verticalCenter
                            name: "file-pdf"
                            size: 15
                            color: Theme.textMuted
                        }
                        Text {
                            objectName: "sign-output-path"
                            anchors.left: pdfIcon.right
                            anchors.leftMargin: 7
                            anchors.right: parent.right
                            anchors.rightMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            textFormat: Text.PlainText
                            text: dialog.outputPath
                            color: Theme.text
                            font.pixelSize: Theme.fontSm
                            elide: Text.ElideMiddle
                        }
                    }
                    Button {
                        id: changeButton
                        objectName: "sign-output-change"
                        anchors.right: parent.right
                        text: qsTr("Change…")
                        enabled: !dialog.signingNow
                        onClicked: {
                            outputDialog.selectedFile = "file://" + dialog.outputPath
                            outputDialog.open()
                        }
                    }
                }
                Text {
                    width: parent.width
                    textFormat: Text.PlainText
                    text: dialog.outputProblem !== "" ? dialog.outputProblem : qsTr("The original file stays as it is.")
                    color: dialog.outputProblem !== "" ? Theme.danger : Theme.textFaint
                    font.pixelSize: Theme.fontXs
                    wrapMode: Text.Wrap
                }
            }

            // ---- Why the last attempt failed ----
            Rectangle {
                objectName: "sign-error"
                readonly property bool shown: dialog.signing.phase === SigningController.SignFailed
                                               || dialog.signing.phase === SigningController.ExportFailed
                visible: shown
                width: parent.width
                height: shown ? failure.implicitHeight + 22 : 0
                radius: Theme.radius
                color: Qt.rgba(Theme.danger.r, Theme.danger.g, Theme.danger.b, Theme.dark ? 0.16 : 0.08)
                border.width: 1
                border.color: Qt.rgba(Theme.danger.r, Theme.danger.g, Theme.danger.b, 0.45)
                Icon {
                    id: failureIcon
                    x: 12
                    y: 12
                    name: "warning-circle"
                    filled: true
                    size: 16
                    color: Theme.danger
                }
                Column {
                    id: failure
                    anchors.left: failureIcon.right
                    anchors.leftMargin: 10
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    y: 11
                    spacing: 2
                    Text {
                        width: parent.width
                        textFormat: Text.PlainText
                        text: dialog.signing.phase === SigningController.ExportFailed ? qsTr("The certificate was not saved") : qsTr("The document was not signed")
                        color: Theme.text
                        font.pixelSize: Theme.fontSm
                        font.weight: Font.DemiBold
                    }
                    Text {
                        objectName: "sign-error-reason"
                        width: parent.width
                        textFormat: Text.PlainText
                        text: dialog.signing.error.replace(/^Signing failed: /, "")
                        color: Theme.textMuted
                        font.pixelSize: Theme.fontSm
                        lineHeight: 1.25
                        wrapMode: Text.Wrap
                    }
                }
            }
        }
    }

    actions: [
        Row {
            visible: dialog.signingNow
            height: Theme.control
            spacing: 8
            Spinner { size: 16; anchors.verticalCenter: parent.verticalCenter }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                textFormat: Text.PlainText
                text: qsTr("Signing…")
                color: Theme.textMuted
                font.pixelSize: Theme.fontSm
            }
            Item { width: 8; height: 1 }
        },
        Button {
            objectName: "sign-cancel"
            text: qsTr("Cancel")
            enabled: !dialog.signingNow
            onClicked: dialog.close()
        },
        Button {
            objectName: "sign-confirm"
            kind: "primary"
            iconName: "signature"
            text: qsTr("Sign")
            enabled: dialog.canSign
            onClicked: dialog.submit()
        }
    ]

    FileDialog {
        id: outputDialog
        title: qsTr("Save the signed copy as")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("PDF files (*.pdf)")]
        onAccepted: dialog.outputPath = App.localPath(selectedFile.toString())
    }

    FileDialog {
        id: certificateDialog
        title: qsTr("Export certificate")
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("Certificates (*.cer)")]
        onAccepted: dialog.signing.exportCertificate(dialog.identity, selectedFile.toString())
    }
}
