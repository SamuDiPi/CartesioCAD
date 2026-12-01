// Ricerca dei comandi (modello: CommandSearch): campo, risultati con la posizione nella barra e stella dei preferiti.
import QtQuick
import CartesioCAD

Rectangle {
    id: root
    color: Theme.window
    border.color: Theme.fieldBorder
    property int selected: 0

    function move(step) {
        const count = finder.results.length
        if (count > 0) {
            selected = (selected + step + count) % count
            list.positionViewAtIndex(selected, ListView.Contain)
        }
    }

    Connections {
        target: finder
        function onResultsChanged() { if (root.selected >= finder.results.length) root.selected = 0 }
    }

    Rectangle {
        id: box
        x: 12; y: 12
        width: parent.width - 24
        height: 34
        radius: 6
        color: Theme.field
        border.color: Theme.accent
        TextInput {
            id: input
            x: 12
            width: parent.width - 24
            anchors.verticalCenter: parent.verticalCenter
            focus: true
            color: Theme.text
            selectionColor: Theme.selection
            selectByMouse: true
            clip: true
            font.pixelSize: Theme.px(14)
            onTextEdited: { root.selected = 0; finder.search(text) }
            Keys.onDownPressed: root.move(1)
            Keys.onUpPressed: root.move(-1)
            Keys.onReturnPressed: finder.run(root.selected)
            Keys.onEnterPressed: finder.run(root.selected)
            Keys.onEscapePressed: finder.cancel()
            Component.onCompleted: forceActiveFocus()
            Text {
                visible: input.text.length === 0
                text: qsTr("Cerca un comando: taglia, quota, stampa...")
                color: Theme.muted
                font: input.font
            }
        }
    }

    ListView {
        id: list
        anchors.top: box.bottom
        anchors.topMargin: 8
        anchors.bottom: hint.top
        anchors.bottomMargin: 6
        x: 12
        width: parent.width - 24
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: finder.results
        delegate: Rectangle {
            id: line
            required property var modelData
            required property int index
            width: list.width
            height: 46
            radius: 4
            color: index === root.selected ? Theme.checked : lineArea.containsMouse ? Theme.hover : "transparent"
            MouseArea {
                id: lineArea
                anchors.fill: parent
                hoverEnabled: true
                onClicked: { root.selected = line.index; finder.run(line.index) }
            }
            Image {
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                source: line.modelData.icon
                sourceSize: Qt.size(20, 20)
                width: 20; height: 20
                opacity: line.modelData.enabled ? 1 : 0.45
            }
            Column {
                x: 42
                width: parent.width - x - rightPart.width - 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Text {
                    width: parent.width
                    text: line.modelData.name
                    textFormat: Text.PlainText
                    color: line.modelData.enabled ? Theme.text : Theme.muted
                    font.pixelSize: Theme.px(13)
                    elide: Text.ElideRight
                }
                Text {
                    width: parent.width
                    text: line.modelData.enabled ? line.modelData.where
                                                 : line.modelData.where + "  ·  " + qsTr("non disponibile ora")
                    textFormat: Text.PlainText
                    color: Theme.muted
                    font.pixelSize: Theme.px(11)
                    elide: Text.ElideRight
                }
            }
            Row {
                id: rightPart
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: line.modelData.command
                    color: Theme.muted
                    font.family: "Consolas"
                    font.pixelSize: Theme.px(11)
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: text.length > 0
                    text: line.modelData.keys
                    color: Theme.accentText
                    font.pixelSize: Theme.px(11)
                }
                Item {
                    width: 24; height: 24
                    visible: line.modelData.canFavorite
                    Text {
                        anchors.centerIn: parent
                        text: line.modelData.favorite ? "★" : "☆"
                        color: line.modelData.favorite || starArea.containsMouse ? Theme.accentText : Theme.muted
                        font.pixelSize: Theme.px(16)
                    }
                    MouseArea {
                        id: starArea
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: finder.favorite(line.index)
                    }
                }
            }
        }
        Text {
            visible: input.text.trim().length > 0 && list.count === 0
            anchors.centerIn: parent
            text: qsTr("Nessun comando trovato")
            color: Theme.muted
            font.pixelSize: Theme.px(13)
        }
    }

    Text {
        id: hint
        x: 14
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 10
        width: parent.width - 28
        text: qsTr("Frecce e Invio per scegliere, Esc per chiudere, la stella per metterlo fra i preferiti")
        color: Theme.muted
        font.pixelSize: Theme.px(11)
        elide: Text.ElideRight
    }
}
