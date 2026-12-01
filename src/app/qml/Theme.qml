// Colori del tema in uso: vengono tutti dalla tabella di Theme.cpp (themeData).
pragma Singleton
import QtQuick

QtObject {
    readonly property bool dark: themeData.dark
    // Dimensione dei testi: px(12) diventa 14 con il testo grande.
    readonly property real scale: themeData.scale
    function px(size) { return Math.round(size * scale) }

    readonly property color window: themeData.window
    readonly property color bar: themeData.bar
    readonly property color border: themeData.border
    readonly property color border2: themeData.border2
    readonly property color separator: themeData.separator
    readonly property color panelTitle: themeData.panelTitle
    readonly property color raised: themeData.raised
    readonly property color row: themeData.row
    readonly property color rowAlt: themeData.rowAlt
    readonly property color drawing: themeData.drawing
    readonly property color text: themeData.text
    readonly property color strong: themeData.strong
    readonly property color muted: themeData.muted
    readonly property color muted2: themeData.muted2
    readonly property color muted3: themeData.muted3
    readonly property color disabled: themeData.disabled
    readonly property color error: themeData.error
    readonly property color hover: themeData.hover
    readonly property color buttonHover: themeData.buttonHover
    readonly property color hoverBorder: themeData.hoverBorder
    readonly property color hoverBorder2: themeData.hoverBorder2
    readonly property color tabHover: themeData.tabHover
    readonly property color field: themeData.field
    readonly property color fieldBorder: themeData.fieldBorder
    readonly property color commandBar: themeData.commandBar
    readonly property color ok: themeData.ok
    readonly property color warn: themeData.warn
    readonly property color bad: themeData.bad
    readonly property color info: themeData.info
    readonly property color okBack: themeData.okBack
    readonly property color warnBack: themeData.warnBack
    readonly property color warnBorder: themeData.warnBorder
    readonly property color warnText: themeData.warnText
    readonly property color badBack: themeData.badBack
    readonly property color guide: themeData.guide
    readonly property color accent: themeData.accent
    readonly property color accentHover: themeData.accentHover
    readonly property color accentDown: themeData.accentDown
    readonly property color accentText: themeData.accentText
    readonly property color accentInk: themeData.accentInk
    readonly property color selection: themeData.selection
    readonly property color checked: themeData.checked
}
