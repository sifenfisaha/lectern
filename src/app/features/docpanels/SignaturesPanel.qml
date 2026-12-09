// Digital signatures: who signed this document and whether it is unchanged since, and a way to
// sign it.
import QtQuick
import QtQuick.Templates as T
import Lectern

Item {
    id: panel
    objectName: "signatures-panel"

    required property DocumentSession session
    required property PdfView view
    /// For scenarios: the checked signatures and the signing controller.
    readonly property alias signatures: signatures
    readonly property alias signing: signing
    readonly property alias signDialog: signDialog
    readonly property int status: session ? session.status : DocumentSession.Loading
    readonly property bool hasRows: signatures.count > 0

    /// What each verdict tells a reader: a few words, one sentence, an icon and a colour.
    readonly property var verdicts: ({
        valid: {
            title: qsTr("Valid"), icon: "seal-check", color: Theme.success,
            text: qsTr("Nothing has changed since it was signed, and this computer trusts the signer's certificate.")
        },
        modified: {
            title: qsTr("Changed after signing"), icon: "seal-warning", color: Theme.danger,
            text: qsTr("The signed content was altered after it was signed. Do not rely on this document.")
        },
        untrusted: {
            title: qsTr("Signer not trusted"), icon: "shield-warning", color: Theme.warning,
            text: qsTr("Nothing has changed since it was signed, but nothing on this computer vouches for who the signer is.")
        },
        expired: {
            title: qsTr("Certificate expired"), icon: "clock-countdown", color: Theme.warning,
            text: qsTr("Nothing has changed since it was signed, but the signer's certificate has expired, so who signed cannot be confirmed.")
        },
        revoked: {
            title: qsTr("Certificate withdrawn"), icon: "prohibit", color: Theme.danger,
            text: qsTr("Whoever issued the signer's certificate has withdrawn it. Do not rely on this signature.")
        },
        unknown: {
            title: qsTr("Could not be checked"), icon: "seal-question", color: Theme.textMuted,
            text: qsTr("Lectern could not check this signature. It may use a method Lectern does not support.")
        }
    })

    component Fact: Column {
        property string label
        property string value
        visible: value !== ""
        width: parent.width
        spacing: 1
        Text {
            text: parent.label
            color: Theme.textFaint
            font.pixelSize: Theme.fontXs
            font.weight: Font.Medium
        }
        Text {
            width: parent.width
            text: parent.value
            color: Theme.text
            font.pixelSize: Theme.fontSm
            lineHeight: 1.2
            wrapMode: Text.Wrap
        }
    }

    function sign() {
        signDialog.open()
    }

    // After signing, the new tab opens on its signatures. The shell offers no way to pick a
    // tab's sidebar panel, so the page that holds the new view is found by its properties.
    property string revealName: ""
    function reveal(view) {
        for (let item = view; item; item = item.parent) {
            if (item.sidebarPanel !== undefined && item.sidebarOpen !== undefined) {
                item.sidebarOpen = true
                item.sidebarPanel = "signatures"
                return
            }
        }
    }
    Connections {
        target: App
        enabled: panel.revealName !== ""
        function onActiveViewChanged() {
            const view = App.activeView
            if (view && view.session && view.session.fileName === panel.revealName) {
                panel.revealName = ""
                panel.reveal(view)
            }
        }
    }

    SignatureList {
        id: signatures
        session: panel.session
    }

    SigningController {
        id: signing
        onSignedTo: path => {
            signDialog.close()
            panel.revealName = App.fileName(path)
            App.openFile(path)
            App.toast(qsTr("Signed. The signed copy is %1.").arg(App.fileName(path)), "success")
        }
        onCertificateExported: path => App.toast(qsTr("Certificate saved as %1").arg(App.fileName(path)), "success")
    }

    // ---- States before there is a list ----

    DocPanelMessage {
        visible: panel.status === DocumentSession.Loading
        busy: true
        title: qsTr("Opening the document…")
    }
    DocPanelMessage {
        visible: panel.status === DocumentSession.NeedsPassword
        iconName: "lock-key"
        title: qsTr("This document is locked")
        text: qsTr("Unlock it to check its signatures.")
    }
    DocPanelMessage {
        visible: panel.status === DocumentSession.Failed
        iconName: "file-x"
        title: qsTr("This file could not be opened")
    }
    DocPanelMessage {
        objectName: "signatures-checking"
        visible: panel.status === DocumentSession.Ready && signatures.state === SignatureList.Checking && !panel.hasRows
        busy: true
        title: qsTr("Checking signatures…")
    }
    DocPanelMessage {
        objectName: "signatures-failed"
        visible: panel.status === DocumentSession.Ready && signatures.state === SignatureList.Failed
        iconName: "warning-circle"
        title: qsTr("The signatures could not be checked")
        text: signatures.error
        actionText: qsTr("Try again")
        actionIcon: "arrow-clockwise"
        actionName: "signatures-retry"
        onAction: signatures.refresh()
    }
    DocPanelMessage {
        objectName: "signatures-empty"
        visible: panel.status === DocumentSession.Ready && signatures.state === SignatureList.Ready && !panel.hasRows
        iconName: "signature"
        title: qsTr("No signatures")
        text: qsTr("Nobody has signed this document. Sign it to show that it comes from you and has not changed since.")
        actionText: qsTr("Sign document…")
        actionIcon: "signature"
        actionName: "signatures-sign-empty"
        onAction: panel.sign()
    }

    // ---- The list ----

    Item {
        id: header
        visible: panel.hasRows
        width: parent.width
        height: 40
        Text {
            objectName: "signatures-summary"
            anchors.left: parent.left
            anchors.leftMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            text: signatures.count === 1 ? qsTr("1 signature") : qsTr("%1 signatures").arg(signatures.count)
            color: Theme.textMuted
            font.pixelSize: Theme.fontSm
        }
        Spinner {
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            size: 14
            visible: signatures.state === SignatureList.Checking
        }
    }

    ListView {
        id: list
        objectName: "signatures-list"
        visible: panel.hasRows
        anchors.top: header.bottom
        anchors.bottom: footer.top
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: 6
        anchors.rightMargin: 6
        model: signatures
        spacing: 4
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        T.ScrollBar.vertical: ScrollBar {}

        delegate: T.ItemDelegate {
            id: row

            required property int index
            required property string signer
            required property string signedAt
            required property string verdict
            required property bool whole
            required property int page
            required property real offset
            required property string subject
            required property string issuer
            required property bool selfSigned
            required property string validity
            required property string reason
            required property string location
            required property bool own
            readonly property var meaning: panel.verdicts[verdict] ?? panel.verdicts.unknown
            property bool expanded: false

            objectName: "signature-row"
            width: list.width
            height: summary.height + (expanded ? details.implicitHeight : 0)
            clip: true
            hoverEnabled: true
            onClicked: expanded = !expanded
            Behavior on height { NumberAnimation { duration: Theme.normal; easing.type: Easing.OutCubic } }

            background: Rectangle {
                radius: Theme.radius
                color: row.down ? Theme.pressed : row.hovered && !row.expanded ? Theme.hover : row.expanded ? Theme.sunken : "transparent"
                FocusRing { visible: row.visualFocus }
            }
            contentItem: Item {
                Item {
                    id: summary
                    width: parent.width
                    height: 64

                    Rectangle {
                        id: badge
                        x: 8
                        y: 12
                        width: 34
                        height: 34
                        radius: 17
                        color: Qt.rgba(row.meaning.color.r, row.meaning.color.g, row.meaning.color.b, Theme.dark ? 0.2 : 0.13)
                        Icon {
                            anchors.centerIn: parent
                            name: row.meaning.icon
                            size: 19
                            filled: true
                            color: row.meaning.color
                        }
                    }
                    Column {
                        anchors.left: badge.right
                        anchors.leftMargin: 12
                        anchors.right: caret.left
                        anchors.rightMargin: 4
                        anchors.verticalCenter: badge.verticalCenter
                        spacing: 2
                        Text {
                            objectName: "signature-signer"
                            width: parent.width
                            text: row.signer
                            color: Theme.text
                            font.pixelSize: Theme.fontMd
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                        }
                        Text {
                            objectName: "signature-status"
                            width: parent.width
                            text: row.meaning.title
                            color: Theme.text
                            font.pixelSize: Theme.fontSm
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                        }
                        Text {
                            visible: row.signedAt !== ""
                            width: parent.width
                            text: qsTr("Signed %1").arg(row.signedAt)
                            color: Theme.textFaint
                            font.pixelSize: Theme.fontXs
                            elide: Text.ElideRight
                        }
                    }
                    Icon {
                        id: caret
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.verticalCenter: badge.verticalCenter
                        name: "caret-down"
                        size: 13
                        color: Theme.textFaint
                        rotation: row.expanded ? 180 : 0
                        Behavior on rotation { NumberAnimation { duration: Theme.fast } }
                    }
                }

                Column {
                    id: details
                    objectName: "signature-details"
                    anchors.top: summary.bottom
                    x: 54
                    width: parent.width - x - 12
                    topPadding: 0
                    bottomPadding: 14
                    spacing: 10
                    opacity: row.expanded ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: Theme.normal } }

                    Text {
                        width: parent.width
                        text: row.meaning.text + (row.own && row.verdict === "untrusted"
                            ? " " + qsTr("It is one of your own identities, and others see the same until they trust your certificate.") : "")
                        color: Theme.textMuted
                        font.pixelSize: Theme.fontSm
                        lineHeight: 1.3
                        wrapMode: Text.Wrap
                    }

                    Fact { objectName: "signature-subject"; label: qsTr("Issued to"); value: row.subject }
                    Fact {
                        objectName: "signature-issuer"
                        label: qsTr("Issued by")
                        value: row.issuer === "" ? "" : row.selfSigned ? qsTr("%1 (self-signed)").arg(row.issuer) : row.issuer
                    }
                    Fact { objectName: "signature-validity"; label: qsTr("Certificate valid"); value: row.validity }
                    Fact {
                        objectName: "signature-coverage"
                        label: qsTr("Covers")
                        value: row.whole ? qsTr("The whole document")
                                         : qsTr("The document as it was when signed. Content was added later.")
                    }
                    Fact { label: qsTr("Reason"); value: row.reason }
                    Fact { label: qsTr("Place"); value: row.location }
                    Button {
                        objectName: "signature-show"
                        visible: row.page >= 0
                        implicitHeight: 26
                        leftPadding: 8
                        rightPadding: 8
                        kind: "ghost"
                        iconName: "arrow-square-out"
                        text: qsTr("Show on page %1").arg(row.page + 1)
                        onClicked: panel.view.goTo(row.page, Math.max(0, row.offset - 40))
                    }
                }
            }
        }
    }

    Item {
        id: footer
        visible: panel.hasRows
        anchors.bottom: parent.bottom
        width: parent.width
        height: visible ? 56 : 0
        Divider {
            width: parent.width
        }
        Button {
            objectName: "signatures-sign"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.margins: 12
            anchors.verticalCenter: parent.verticalCenter
            iconName: "signature"
            text: qsTr("Add your signature…")
            enabled: panel.status === DocumentSession.Ready
            onClicked: panel.sign()
        }
    }

    SignDialog {
        id: signDialog
        session: panel.session
        view: panel.view
        signing: signing
    }
}
