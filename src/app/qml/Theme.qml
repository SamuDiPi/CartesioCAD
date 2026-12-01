// Colori del tema Grafite (gli stessi di Theme.cpp per i widget).
pragma Singleton
import QtQuick

QtObject {
    readonly property color window: "#23272c"
    readonly property color bar: "#17191c"
    readonly property color border: "#101214"
    readonly property color border2: "#34393f"
    readonly property color separator: "#343a41"
    readonly property color panelTitle: "#23272c"
    readonly property color raised: "#2a2f35"
    readonly property color row: "#1b1e22"
    readonly property color rowAlt: "#202429"
    readonly property color drawing: "#212830"
    readonly property color text: "#f1f3f5"
    readonly property color muted: "#aeb7c1"
    readonly property color muted2: "#b4bcc6"
    readonly property color muted3: "#c9d0d8"
    readonly property color accent: "#ff7a5c"
    readonly property color accentHover: "#ff967d"
    readonly property color accentDown: "#e8654a"
    readonly property color accentText: "#ffb4a1"   // testo color corallo su sfondo scuro
    readonly property color accentInk: "#1d0f0b"     // testo sopra il corallo: il bianco si leggerebbe male
    readonly property color error: "#ff9fb2"        // errori: più rosa del corallo, sempre con il messaggio
    readonly property color selection: "#8a4a3a"    // testo selezionato (bianco sopra)
    readonly property color checked: "#5a3a32"
    readonly property color hover: "#343a41"
    readonly property color buttonHover: "#454c55"
    readonly property color hoverBorder: "#5d6670"
    readonly property color hoverBorder2: "#89949f"
    readonly property color tabHover: "#2a2f35"
    readonly property color field: "#17191c"
    readonly property color fieldBorder: "#68727d"
    readonly property color commandBar: "#f023272c"
}
