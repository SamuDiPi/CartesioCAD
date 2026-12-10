// Schede dei disegni aperti, con la scheda Disegno e il pulsante "+" (modello: TabsModel in C++).
// Con molti disegni o nomi lunghi: ogni scheda ha una larghezza massima (nome accorciato a metà, intero nel
// suggerimento), le schede si stringono fino a una larghezza minima, poi la fila scorre con la rotellina e
// porta sempre in vista il disegno corrente; il pulsante "▾" in fondo elenca tutti i disegni aperti.
import QtQuick
import CartesioCAD

Rectangle {
    id: root
    color: Theme.bar

    readonly property int count: tabs.tabs.length
    readonly property real plusWidth: 30
    readonly property real listWidth: 28
    // Spazio per le schede: tutta la barra meno "+" e, se serve, "▾".
    readonly property real room: width - 8 - plusWidth - (overflow ? listWidth : 0)
    readonly property real maxTab: Theme.px(280)
    readonly property real minTab: Theme.px(170)
    // Larghezza massima di una scheda: si stringono tutte insieme, mai sotto il minimo.
    readonly property real cap: count > 0 ? Math.max(minTab, Math.min(maxTab, (width - 8 - plusWidth - listWidth) / count - 1))
                                          : maxTab
    readonly property bool overflow: row.width > width - 8 - plusWidth

    function ensureVisible() {
        const item = strip.itemAt(tabs.currentIndex)
        if (!item)
            return
        if (item.x < flick.contentX)
            flick.contentX = item.x
        else if (item.x + item.width > flick.contentX + flick.width)
            flick.contentX = item.x + item.width - flick.width
    }
    Connections {
        target: tabs
        function onCurrentChanged() { Qt.callLater(root.ensureVisible) }
        function onTabsChanged() { Qt.callLater(root.ensureVisible) }
    }
    onWidthChanged: Qt.callLater(root.ensureVisible)

    Flickable {
        id: flick
        x: 4
        y: 4
        width: Math.min(row.width, Math.max(0, root.room))
        height: parent.height - 4
        contentWidth: row.width
        contentHeight: height
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        interactive: root.overflow

        // Rotellina (anche verticale) per scorrere le schede quando non ci stanno.
        WheelHandler {
            enabled: root.overflow
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (event) => {
                const delta = event.angleDelta.y !== 0 ? event.angleDelta.y : event.angleDelta.x
                const step = event.pixelDelta.x !== 0 || event.pixelDelta.y !== 0
                             ? (event.pixelDelta.y !== 0 ? event.pixelDelta.y : event.pixelDelta.x) : delta / 120 * 80
                flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, flick.contentX - step))
            }
        }

        Row {
            id: row
            height: parent.height
            spacing: 1
            Repeater {
                id: strip
                model: tabs.tabs
                delegate: Rectangle {
                    id: tab
                    required property var modelData
                    required property int index
                    readonly property bool current: index === tabs.currentIndex
                    readonly property real padding: modelData.closable ? 46 : 28
                    width: Math.min(label.implicitWidth + padding, Math.max(root.cap, padding + 40))
                    height: parent.height
                    color: current ? Theme.drawing : (area.containsMouse ? Theme.hover : Theme.raised)
                    border.color: Theme.border2
                    Rectangle { visible: tab.current; width: parent.width; height: 2; color: Theme.accent }
                    Text {
                        id: label
                        x: 14
                        width: tab.width - tab.padding
                        anchors.verticalCenter: parent.verticalCenter
                        text: tab.modelData.text
                        elide: Text.ElideMiddle
                        color: tab.current ? Theme.strong : Theme.muted3
                        font.pixelSize: Theme.px(12)
                    }
                    MouseArea {
                        id: area
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                        // Nome intero quando è accorciato.
                        onEntered: {
                            if (label.truncated) {
                                const p = mapToGlobal(0, height + 4)
                                ui.showToolTip(p.x, p.y, tab.modelData.text)
                            }
                        }
                        onExited: ui.hideToolTip()
                        onClicked: (mouse) => {
                            if (mouse.button === Qt.MiddleButton && tab.modelData.closable)
                                tabs.requestClose(tab.index)
                            else
                                tabs.select(tab.index)
                        }
                    }
                    Rectangle {
                        visible: tab.modelData.closable
                        width: 16; height: 16
                        radius: 2
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        color: closeArea.containsMouse ? "#b03a2e" : "transparent"
                        Text {
                            anchors.centerIn: parent
                            text: "×"
                            color: closeArea.containsMouse ? "white" : tab.current ? Theme.strong : Theme.muted
                            font.pixelSize: Theme.px(14)
                        }
                        MouseArea {
                            id: closeArea
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: tabs.requestClose(tab.index)
                        }
                    }
                }
            }
        }
    }

    // Ombra sul bordo destro quando ci sono altre schede nascoste a destra.
    Rectangle {
        visible: root.overflow && flick.contentX + flick.width < flick.contentWidth - 1
        x: flick.x + flick.width - 12
        y: flick.y
        width: 12
        height: flick.height
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.0; color: "transparent" }
            GradientStop { position: 1.0; color: Theme.bar }
        }
    }
    Rectangle {
        visible: root.overflow && flick.contentX > 1
        x: flick.x
        y: flick.y
        width: 12
        height: flick.height
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0.0; color: Theme.bar }
            GradientStop { position: 1.0; color: "transparent" }
        }
    }

    Rectangle {
        x: flick.x + flick.width + 1
        y: 4
        width: root.plusWidth
        height: parent.height - 4
        color: plusArea.containsMouse ? Theme.hover : "transparent"
        Text {
            anchors.centerIn: parent
            text: "+"
            color: Theme.muted3
            font.pixelSize: Theme.px(18)
        }
        MouseArea {
            id: plusArea
            anchors.fill: parent
            hoverEnabled: true
            onEntered: { const p = mapToGlobal(0, height + 4); ui.showToolTip(p.x, p.y, qsTr("Nuovo disegno")) }
            onExited: ui.hideToolTip()
            onClicked: tabs.requestNew()
        }
    }

    // Elenco di tutti i disegni aperti, quando non ci stanno tutti.
    Rectangle {
        visible: root.overflow
        anchors.right: parent.right
        anchors.rightMargin: 2
        y: 4
        width: root.listWidth
        height: parent.height - 4
        color: listArea.containsMouse ? Theme.hover : "transparent"
        Text {
            anchors.centerIn: parent
            text: "▾"
            color: Theme.muted3
            font.pixelSize: Theme.px(14)
        }
        MouseArea {
            id: listArea
            anchors.fill: parent
            hoverEnabled: true
            onEntered: { const p = mapToGlobal(0, height + 4); ui.showToolTip(p.x, p.y, qsTr("Tutti i disegni aperti")) }
            onExited: ui.hideToolTip()
            onClicked: {
                ui.hideToolTip()
                const p = mapToGlobal(0, height)
                tabs.requestList(p.x, p.y)
            }
        }
    }

    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.border }
}
