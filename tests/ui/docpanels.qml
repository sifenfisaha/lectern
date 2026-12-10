// SPDX-License-Identifier: GPL-3.0-or-later
// Attached files and digital signatures in the document sidebar.
//
// Attachments: list, save (with pdfdetach as the reference), refuse to overwrite, preview text
// and pictures, confirm before handing a file to another app, and keep hostile names inside the
// chosen folder. Signatures: an unsigned document, a new identity, a visible stamp, the signed
// copy in a new tab with its signature checked, pdfsig's agreement, and a failed attempt.
import QtQuick
import Lectern

QtObject {
    id: scenario

    property var panel: null
    property var signPanel: null
    property string attachmentsPath: Driver.fixture("attachments.pdf")
    property string hostilePath: Driver.fixture("docpanels/hostile.pdf")
    property string savedNotes: Driver.outputPath("saved-notes.txt")
    property string allFolder: Driver.outputPath("all")
    property string unsignedPath: ""
    property string unsignedDigest: ""
    property string signedPath: Driver.outputPath("twocol-signed.pdf")
    property string certificatePath: Driver.outputPath("test-signer.cer")
    property int tabsBefore: 0

    function rows() {
        return Driver.findAll("attachment-row")
    }
    function rowNamed(name) {
        return rows().find(row => row.name === name) ?? null
    }
    function digest(path) {
        return Driver.run("sha256sum", [path]).split(" ")[0]
    }
    function toastSays(text) {
        return Driver.findAll("toast").some(toast => toast.message.indexOf(text) >= 0)
    }
    function activeName() {
        return App.activeView && App.activeView.session ? App.activeView.session.fileName : ""
    }
    function shoot(name) {
        Driver.shot("docpanels-" + name + "-" + Theme.name)
    }

    property var steps: [
        () => {
            Driver.run("rm", ["-rf", allFolder, savedNotes, Driver.outputPath("saved-notes (2).txt"), signedPath, certificatePath,
                              Driver.outputPath("twocol-signed (2).pdf"), Driver.outputPath("escape.txt")])
            Driver.run("mkdir", ["-p", allFolder])
            // A file already in the folder, to prove "Save all" never replaces one.
            Driver.run("sh", ["-c", "printf keep > \"$1\"", "sh", allFolder + "/page.png"])
            App.openFile(attachmentsPath)
        },
        () => () => activeName() === "attachments.pdf" && App.activeView.pageCount > 0,
        () => { Driver.clickName("sidebar-toggle") },
        () => 400,
        () => { Driver.clickName("sidebar-panel-attachments") },
        () => () => {
            panel = Driver.find("attachments-panel")
            return panel !== null && panel.attachments.count === 2 && rows().length === 2
        },

        // ---- The list ----
        () => {
            const names = rows().map(row => row.name).sort()
            Driver.check(names.join(",") === "notes.txt,reading.csv", "both attached files are listed, got " + names)
            const sizes = rows().map(row => row.sizeText)
            Driver.check(sizes.every(size => /^\d+(\.\d+)? (bytes|B|KB)$/.test(size)), "each row shows a size, got " + sizes)
            const meta = Driver.findAll("attachment-meta").map(item => item.text)
            Driver.check(meta.every(text => text.indexOf(" · ") > 0), "each row shows its size and type, got " + meta)
            Driver.check(rowNamed("notes.txt").description === "Plain text notes", "the description shows")
            Driver.check(Driver.find("attachments-summary").text.indexOf("2 files") === 0, "the header counts the files")
            shoot("attachments")
        },

        // ---- Save as, compared with pdfdetach ----
        () => { panel.attachments.saveAs(rowNamed("notes.txt").index, savedNotes) },
        () => () => Driver.fileExists(savedNotes),
        () => 200,
        () => {
            const reference = Driver.outputPath("pdfdetach-notes.txt")
            Driver.run("pdfdetach", ["-savefile", "notes.txt", "-o", reference, attachmentsPath])
            const saved = Driver.readFile(savedNotes)
            Driver.check(saved !== "" && saved === Driver.readFile(reference), "the saved file matches what pdfdetach extracts")
            Driver.check(toastSays("Saved saved-notes.txt"), "a toast confirms the save")
            // Saving again to the same path asks instead of overwriting.
            panel.attachments.saveAs(rowNamed("notes.txt").index, savedNotes)
        },
        () => () => Driver.find("attachment-keep-both") !== null,
        () => {
            shoot("replace")
            Driver.clickName("attachment-keep-both")
        },
        () => () => Driver.fileExists(Driver.outputPath("saved-notes (2).txt")),
        () => 200,
        () => {
            Driver.check(Driver.readFile(Driver.outputPath("saved-notes (2).txt")) === Driver.readFile(savedNotes),
                         "keep both writes a second copy beside the first")
        },

        // ---- The text preview ----
        () => { Driver.clickItem(rowNamed("notes.txt")) },
        () => () => {
            const text = Driver.find("attachment-preview-text")
            return text !== null && text.text.length > 0
        },
        () => 300,
        () => {
            Driver.check(Driver.find("attachment-preview-text").text === Driver.readFile(savedNotes), "the preview shows the file's text")
            shoot("preview")
            App.theme = "dark"
        },
        () => 500,
        () => { shoot("preview") },
        () => { Driver.key("Escape") },
        () => 400,
        () => {
            Driver.check(Driver.find("attachment-preview-text") === null, "Escape closes the preview")
            shoot("attachments")
            App.theme = "light"
        },
        () => 400,

        // ---- A document with hostile attachments ----
        () => { App.openFile(hostilePath) },
        () => () => activeName() === "hostile.pdf" && App.activeView.pageCount > 0,
        () => 300,
        () => { Driver.clickName("sidebar-panel-attachments") },
        () => () => {
            panel = Driver.find("attachments-panel")
            return panel !== null && panel.attachments.count === 8 && rows().length === 8
        },
        () => {
            Driver.check(rowNamed("../../escape.txt") !== null, "a name with a path is listed as written in the document")
            panel.attachments.saveAll(allFolder)
        },
        () => () => !panel.attachments.savingAll && toastSays("Saved 8 files"),
        () => {
            const saved = Driver.run("ls", ["-A", allFolder]).trim().split("\n").sort()
            const expected = ["archive.zip", "escape.txt", "fake.txt", "install.sh", "nested.pdf", "notes (2).txt", "notes.txt", "page (2).png", "page.png"]
            Driver.check(saved.join("|") === expected.join("|"), "save all writes every file under a safe, free name, got " + saved.join("|"))
            Driver.check(!Driver.fileExists(allFolder + "/../escape.txt") && !Driver.fileExists(allFolder + "/../../escape.txt"),
                         "no attachment escapes the chosen folder")
            Driver.check(Driver.readFile(allFolder + "/page.png") === "keep", "save all never replaces a file that was there")
            Driver.check(Driver.run("stat", ["-c", "%a", allFolder + "/install.sh"]).trim().indexOf("7") !== 0,
                         "a saved script is not executable")
            shoot("hostile")
        },

        // A ".txt" whose bytes are binary is not shown as text: it goes through the confirmation.
        () => { Driver.clickItem(rowNamed("fake.txt")) },
        () => () => Driver.find("attachment-open-confirm") !== null,
        () => 300,
        () => {
            Driver.check(Driver.find("attachment-preview-text") === null, "binary bytes are never shown as text")
            shoot("open-confirm")
            Driver.clickName("attachment-open-cancel")
        },
        () => 300,
        // An archive goes to another app, and only after the reader confirms.
        () => { Driver.clickItem(rowNamed("archive.zip")) },
        () => () => Driver.find("attachment-open-confirm") !== null,
        () => {
            Driver.check(!toastSays("Opened archive.zip"), "nothing opens before the reader confirms")
            Driver.clickName("attachment-open-confirm")
        },
        () => () => toastSays("Opened archive.zip"),
        () => { Driver.check(toastSays("Opened archive.zip"), "the archive opens with another app once confirmed") },
        // A script is text: it is shown, never run.
        () => { Driver.clickItem(rowNamed("install.sh")) },
        () => () => {
            const text = Driver.find("attachment-preview-text")
            return text !== null && text.text.length > 0
        },
        () => {
            Driver.check(Driver.find("attachment-preview-text").text.indexOf("#!/bin/sh") === 0, "a script shows as its text")
            Driver.key("Escape")
        },
        () => 300,

        // A picture opens in the preview.
        () => { Driver.clickItem(rowNamed("page.png")) },
        () => () => {
            const image = Driver.find("attachment-preview-image")
            return image !== null && image.status === Image.Ready
        },
        () => 300,
        () => {
            const image = Driver.find("attachment-preview-image")
            Driver.check(image.implicitWidth > 50 && image.implicitWidth < 400, "a small picture shows at its own size, " + image.implicitWidth + "x" + image.implicitHeight)
            shoot("preview-image")
            Driver.key("Escape")
        },
        () => 300,
        // A PDF opens in a tab of its own.
        () => {
            tabsBefore = App.tabs.count
            Driver.clickItem(rowNamed("nested.pdf"))
        },
        () => () => activeName() === "nested.pdf",
        () => {
            Driver.check(App.tabs.count === tabsBefore + 1, "the attached PDF opens in a new tab")
        },

        // ---- Signatures: an unsigned document ----
        () => {
            unsignedPath = Driver.copyOfFixture("twocol.pdf")
            unsignedDigest = digest(unsignedPath)
            App.openFile(unsignedPath)
        },
        () => () => activeName() === "twocol.pdf" && App.activeView.pageCount > 0,
        () => 300,
        () => { Driver.clickName("sidebar-panel-signatures") },
        () => () => {
            signPanel = Driver.find("signatures-panel")
            return signPanel !== null && signPanel.signatures.state === SignatureList.Ready
        },
        () => 200,
        () => {
            Driver.check(signPanel.signatures.count === 0 && Driver.find("signatures-empty") !== null, "the panel says the document has no signatures")
            shoot("signatures-empty")
            Driver.clickName("signatures-sign-empty")
        },

        // ---- A new identity ----
        () => () => Driver.find("sign-identity-name") !== null,
        () => 300,
        () => {
            shoot("sign-new-identity")
            Driver.clickName("sign-identity-name")
            Driver.type("Test Signer")
            Driver.clickName("sign-identity-email")
            Driver.type("signer@example.com")
            Driver.clickName("sign-identity-organization")
            Driver.type("Lectern Tests")
        },
        () => { Driver.clickName("sign-identity-create") },
        () => () => signPanel.signing.identities.length === 1 && Driver.find("sign-identity-0") !== null,
        () => 300,
        () => {
            Driver.check(signPanel.signing.identities[0].commonName === "Test Signer", "the new identity is chosen")
            Driver.check(Driver.find("sign-self-signed-note") !== null, "the dialog explains what self-signed means")
            Driver.check(Driver.find("sign-output-path").text === signedPath, "the signed copy goes beside the original, got " + Driver.find("sign-output-path").text)
            Driver.clickName("sign-corner-top-right")
            Driver.clickName("sign-reason")
            Driver.type("Approved for testing")
            Driver.clickName("sign-place")
            Driver.type("Addis Ababa")
        },
        () => () => {
            const picture = Driver.find("sign-page-picture")
            return picture !== null && picture.status === Image.Ready
        },
        () => 400,
        () => {
            const picture = Driver.find("sign-page-picture")
            Driver.check(picture.implicitWidth > 0, "the dialog shows the page the stamp goes on")
            Driver.check(Driver.find("sign-stamp-place").text === "Page 1, top right", "the stamp moves to the corner picked")
            shoot("sign-dialog")
            App.theme = "dark"
        },
        () => 500,
        () => {
            shoot("sign-dialog")
            App.theme = "light"
            signPanel.signing.exportCertificate(signPanel.signing.identities[0].nickname, certificatePath)
        },
        () => () => Driver.fileExists(certificatePath) && !signPanel.signing.busy,
        () => {
            const subject = Driver.run("openssl", ["x509", "-inform", "DER", "-in", certificatePath, "-noout", "-subject"])
            Driver.check(subject.indexOf("Test Signer") >= 0, "the exported certificate is the identity's, got " + subject.trim())
            Driver.clickName("sign-confirm")
        },

        // ---- The signed copy ----
        () => () => Driver.fileExists(signedPath) && activeName() === "twocol-signed.pdf",
        () => 300,
        () => {
            Driver.check(digest(unsignedPath) === unsignedDigest, "the original file is unchanged")
            Driver.check(toastSays("twocol-signed.pdf"), "a toast confirms the signed copy")
            Driver.check(Driver.find("signatures-panel") !== null, "the new tab opens on its signatures")
            Driver.clickName("sidebar-panel-signatures")
        },
        () => () => {
            signPanel = Driver.find("signatures-panel")
            return signPanel !== null && signPanel.signatures.state === SignatureList.Ready && Driver.find("signature-row") !== null
        },
        () => {
            Driver.check(signPanel.signatures.count === 1, "the signed copy has one signature")
            Driver.check(Driver.find("signature-signer").text === "Test Signer", "the signer's name shows")
            Driver.check(Driver.find("signature-status").text === "Signer not trusted", "a self-signed signature reads as not trusted, got " + Driver.find("signature-status").text)
            Driver.clickName("signature-row")
        },
        () => 500,
        () => {
            Driver.check(Driver.find("signature-validity").value.indexOf(" to ") > 0, "the certificate's validity dates show")
            Driver.check(Driver.find("signature-coverage").value === "The whole document", "the signature covers the whole document")
            Driver.check(Driver.find("signature-show").text === "Show on page 1", "the stamp is on page 1")
            const report = Driver.run("pdfsig", [signedPath])
            Driver.check(report.indexOf("Signer Certificate Common Name: Test Signer") >= 0, "pdfsig sees the same signer")
            Driver.check(report.indexOf("Signature is Valid") >= 0, "pdfsig finds the signature valid")
            Driver.check(report.indexOf("Total document signed") >= 0, "pdfsig agrees it covers the whole document")
            Driver.note(report)
            shoot("signatures")
            App.theme = "dark"
        },
        () => 500,
        () => {
            shoot("signatures")
            App.theme = "contrast"
        },
        () => 500,
        () => {
            shoot("signatures")
            App.theme = "light"
        },
        () => 400,

        // ---- A failed attempt keeps the dialog open with the reason ----
        () => { signPanel.sign() },
        () => () => Driver.find("sign-identity-0") !== null,
        () => {
            signPanel.signing.sign(signPanel.session, { identity: "Nobody", outputPath: Driver.outputPath("never.pdf"), page: 0, corner: "" })
        },
        () => () => Driver.find("sign-error-reason") !== null,
        () => 300,
        () => {
            Driver.check(Driver.find("sign-error-reason").text.indexOf("Nobody") >= 0, "the failure says why, got " + Driver.find("sign-error-reason").text)
            Driver.check(!Driver.fileExists(Driver.outputPath("never.pdf")), "a failed signing writes nothing")
            shoot("sign-failed")
            Driver.clickName("sign-cancel")
        },
        () => 300
    ]
}
