// SPDX-License-Identifier: GPL-3.0-or-later
// The app's colours, sizes and timings. Every colour animates when the theme changes.
pragma Singleton
import QtQuick
import Lectern

QtObject {
    id: theme

    /// The theme in effect: "light", "dark", "sepia" or "contrast".
    readonly property string name: App.theme === "system"
        ? (Qt.styleHints.colorScheme === Qt.ColorScheme.Dark ? "dark" : "light") : App.theme
    readonly property bool dark: name === "dark" || name === "contrast"
    readonly property bool highContrast: name === "contrast"

    readonly property var palettes: ({
        light: {
            window: "#f3f4f6", surface: "#ffffff", raised: "#ffffff", sunken: "#eceef2", canvas: "#e4e6eb",
            border: "#e1e4ea", borderStrong: "#cdd1d9",
            text: "#16181d", textMuted: "#59606c", textFaint: "#8b919d",
            accent: "#4263eb", accentHover: "#3653d4", accentText: "#ffffff", accentSoft: "#e8edff",
            hover: "#0d101828", pressed: "#1a101828",
            danger: "#e03131", success: "#2f9e44", warning: "#e8890c",
            shadow: "#38101828", scrim: "#59101828", tip: "#1f2227", tipText: "#f2f3f5"
        },
        dark: {
            window: "#131417", surface: "#1a1c20", raised: "#22252b", sunken: "#0e0f12", canvas: "#0b0c0e",
            border: "#2a2d34", borderStrong: "#3a3e47",
            text: "#e8eaee", textMuted: "#a3a9b4", textFaint: "#6c7280",
            accent: "#8098ff", accentHover: "#99adff", accentText: "#0b1020", accentSoft: "#232c4d",
            hover: "#12ffffff", pressed: "#20ffffff",
            danger: "#ff6b6b", success: "#51cf66", warning: "#fcc419",
            shadow: "#a6000000", scrim: "#8c000000", tip: "#e8eaee", tipText: "#16181d"
        },
        sepia: {
            window: "#eadfc8", surface: "#f6eeda", raised: "#faf3e3", sunken: "#e3d7bc", canvas: "#dbceb1",
            border: "#d8c9a8", borderStrong: "#c4b38f",
            text: "#3d3026", textMuted: "#75644f", textFaint: "#9c8b74",
            accent: "#a0522d", accentHover: "#8b4726", accentText: "#fff8ea", accentSoft: "#ecd9bd",
            hover: "#123d3026", pressed: "#203d3026",
            danger: "#b83a2b", success: "#4d7c3a", warning: "#b7791f",
            shadow: "#473d3026", scrim: "#663d3026", tip: "#3d3026", tipText: "#f6eeda"
        },
        contrast: {
            window: "#000000", surface: "#000000", raised: "#000000", sunken: "#000000", canvas: "#000000",
            border: "#ffffff", borderStrong: "#ffffff",
            text: "#ffffff", textMuted: "#ffffff", textFaint: "#d0d0d0",
            accent: "#ffe600", accentHover: "#fff27a", accentText: "#000000", accentSoft: "#4d4500",
            hover: "#38ffffff", pressed: "#5cffffff",
            danger: "#ff8a80", success: "#69f07c", warning: "#ffe600",
            shadow: "#00000000", scrim: "#cc000000", tip: "#ffffff", tipText: "#000000"
        }
    })
    readonly property var palette: palettes[name] ?? palettes.light

    // Chrome: the window behind everything, then surfaces stacked on it.
    property color window: palette.window
    property color surface: palette.surface
    property color raised: palette.raised
    property color sunken: palette.sunken
    /// The area behind the pages of a document.
    property color canvas: palette.canvas
    property color border: palette.border
    property color borderStrong: palette.borderStrong
    property color text: palette.text
    property color textMuted: palette.textMuted
    property color textFaint: palette.textFaint
    property color accent: palette.accent
    property color accentHover: palette.accentHover
    property color accentText: palette.accentText
    property color accentSoft: palette.accentSoft
    property color hover: palette.hover
    property color pressed: palette.pressed
    property color danger: palette.danger
    property color success: palette.success
    property color warning: palette.warning
    property color shadow: palette.shadow
    property color scrim: palette.scrim
    property color tip: palette.tip
    property color tipText: palette.tipText

    Behavior on window { ColorAnimation { duration: theme.slow } }
    Behavior on surface { ColorAnimation { duration: theme.slow } }
    Behavior on raised { ColorAnimation { duration: theme.slow } }
    Behavior on sunken { ColorAnimation { duration: theme.slow } }
    Behavior on canvas { ColorAnimation { duration: theme.slow } }
    Behavior on border { ColorAnimation { duration: theme.slow } }
    Behavior on borderStrong { ColorAnimation { duration: theme.slow } }
    Behavior on text { ColorAnimation { duration: theme.slow } }
    Behavior on textMuted { ColorAnimation { duration: theme.slow } }
    Behavior on textFaint { ColorAnimation { duration: theme.slow } }
    Behavior on accent { ColorAnimation { duration: theme.slow } }
    Behavior on accentHover { ColorAnimation { duration: theme.slow } }
    Behavior on accentText { ColorAnimation { duration: theme.slow } }
    Behavior on accentSoft { ColorAnimation { duration: theme.slow } }
    Behavior on danger { ColorAnimation { duration: theme.slow } }
    Behavior on success { ColorAnimation { duration: theme.slow } }
    Behavior on warning { ColorAnimation { duration: theme.slow } }

    // The page itself. Taken from the recolour module so the reader and its tests agree.
    readonly property var page: App.pageTheme(App.recolorPages ? name : "light")
    property color pagePaper: page.paper
    property color pageInk: page.ink
    property real pageAmount: page.amount
    property real pageChroma: page.chroma
    property real pageContrast: page.contrast
    property real pagePictureDim: page.pictureDim
    Behavior on pagePaper { ColorAnimation { duration: theme.slow } }
    Behavior on pageInk { ColorAnimation { duration: theme.slow } }
    Behavior on pageAmount { NumberAnimation { duration: theme.slow } }
    Behavior on pageChroma { NumberAnimation { duration: theme.slow } }
    Behavior on pageContrast { NumberAnimation { duration: theme.slow } }
    Behavior on pagePictureDim { NumberAnimation { duration: theme.slow } }

    /// Colours offered for highlights, and for pens.
    readonly property var highlightColors: ["#ffd43b", "#8ce99a", "#74c0fc", "#faa2c1", "#b197fc", "#ffa94d"]
    readonly property var inkColors: ["#e03131", "#1c7ed6", "#2f9e44", "#f08c00", "#212529"]
    /// A fixed set for charts and graph clusters, readable on every theme.
    readonly property var dataColors: name === "sepia"
        ? ["#9a4f24", "#4f7a3a", "#b07c12", "#a4372c", "#6a4f8a", "#2f6f7a", "#c26a1c", "#6b6230"]
        : highContrast
            ? ["#ffd60a", "#00e5ff", "#ff7bff", "#7cff6b", "#ff9f1c", "#9db4ff", "#ff6b6b", "#ffffff"]
            : dark
                ? ["#8098ff", "#63e6be", "#ffd43b", "#ff8787", "#b197fc", "#74c0fc", "#ffa94d", "#a9e34b"]
                : ["#4263eb", "#0ca678", "#e8890c", "#e03131", "#7048e8", "#1c7ed6", "#d9480f", "#5c940d"]

    // Type.
    readonly property int fontXs: 11
    readonly property int fontSm: 12
    readonly property int fontMd: 13
    readonly property int fontLg: 15
    readonly property int fontXl: 18
    readonly property int font2xl: 24
    readonly property int font3xl: 32

    // Space, in a 4 px rhythm.
    readonly property int s1: 4
    readonly property int s2: 8
    readonly property int s3: 12
    readonly property int s4: 16
    readonly property int s5: 24
    readonly property int s6: 32
    readonly property int s7: 48

    readonly property int radiusSm: 4
    readonly property int radius: 6
    readonly property int radiusLg: 10
    readonly property int radiusXl: 14

    /// Height of a button, field or menu row.
    readonly property int control: 30
    readonly property int controlLg: 36
    readonly property int focusRing: highContrast ? 3 : 2

    // Motion.
    readonly property int fast: 90
    readonly property int normal: 160
    readonly property int slow: 240
}
