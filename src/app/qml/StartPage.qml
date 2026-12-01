// Scheda "Inizia" (modello: StartPage): a sinistra le azioni (disegno nuovo, modelli, apertura, progetto), nel resto
// della pagina i documenti (con filtro, preferiti e tre modi di vista) oppure i comandi principali da provare.
import QtQuick
import CartesioCAD

Rectangle {
    id: root
    color: Theme.window

    readonly property color blue: Theme.accent
    readonly property color blueHover: Theme.accentHover

    // ---------------------------------------------------------------- icone disegnate (niente immagini esterne)
    component VecIcon: Canvas {
        id: ic
        property string kind
        property color stroke: Theme.muted3
        width: 28; height: 28
        onKindChanged: requestPaint()
        onStrokeChanged: requestPaint()
        onPaint: {
            const c = getContext("2d");
            c.reset();
            c.strokeStyle = ic.stroke;
            c.fillStyle = ic.stroke;
            c.lineWidth = 1.5;
            c.lineJoin = "round";
            const w = width, h = height;
            if (kind === "folder") {
                c.beginPath();
                c.moveTo(w * .08, h * .25); c.lineTo(w * .38, h * .25); c.lineTo(w * .46, h * .35);
                c.lineTo(w * .86, h * .35); c.lineTo(w * .86, h * .80); c.lineTo(w * .08, h * .80); c.closePath();
                c.globalAlpha = .35; c.fill(); c.globalAlpha = 1; c.stroke();
                c.beginPath(); c.moveTo(w * .08, h * .80); c.lineTo(w * .22, h * .48); c.lineTo(w * .98, h * .48); c.lineTo(w * .86, h * .80); c.stroke();
            } else if (kind === "files") {
                for (let i = 2; i >= 0; --i) {
                    const o = i * w * .1;
                    c.beginPath(); c.rect(w * .12 + o, h * .18 + o * .6, w * .52, h * .56);
                    c.globalAlpha = i === 0 ? .35 : .15; c.fill(); c.globalAlpha = 1; c.stroke();
                }
            } else if (kind === "template") {
                c.beginPath(); c.rect(w * .16, h * .12, w * .6, h * .76); c.stroke();
                c.beginPath(); c.moveTo(w * .26, h * .3); c.lineTo(w * .66, h * .3); c.moveTo(w * .26, h * .44); c.lineTo(w * .66, h * .44);
                c.moveTo(w * .26, h * .58); c.lineTo(w * .52, h * .58); c.stroke();
                c.beginPath(); c.rect(w * .46, h * .66, w * .3, h * .22); c.globalAlpha = .5; c.fill(); c.globalAlpha = 1; c.stroke();
            } else if (kind === "star" || kind === "starOn") {
                c.beginPath();
                for (let k = 0; k < 10; ++k) {
                    const t = -Math.PI / 2 + k * Math.PI / 5, q = (k % 2 ? .19 : .44) * w;
                    if (k === 0) c.moveTo(w / 2 + q * Math.cos(t), h / 2 + q * Math.sin(t));
                    else c.lineTo(w / 2 + q * Math.cos(t), h / 2 + q * Math.sin(t));
                }
                c.closePath();
                if (kind === "starOn") c.fill();
                c.stroke();
            } else if (kind === "viewLarge") {
                for (let k = 0; k < 4; ++k) { c.beginPath(); c.rect(w * (k % 2 ? .54 : .12), h * (k > 1 ? .54 : .12), w * .34, h * .34); c.fill(); }
            } else if (kind === "viewSmall") {
                for (let k = 0; k < 3; ++k) {
                    c.beginPath(); c.rect(w * .14, h * (.12 + k * .28), w * .24, h * .2); c.fill();
                    c.beginPath(); c.rect(w * .46, h * (.17 + k * .28), w * .4, h * .1); c.fill();
                }
            } else if (kind === "viewList") {
                for (let k = 0; k < 5; ++k) { c.beginPath(); c.rect(w * .2, h * (.14 + k * .16), w * .6, h * .07); c.fill(); }
            } else if (kind === "bug") {
                c.beginPath(); c.arc(w / 2, h * .56, w * .22, 0, Math.PI * 2); c.stroke();
                c.beginPath(); c.moveTo(w / 2, h * .34); c.lineTo(w / 2, h * .78);
                c.moveTo(w * .1, h * .5); c.lineTo(w * .28, h * .52); c.moveTo(w * .9, h * .5); c.lineTo(w * .72, h * .52);
                c.moveTo(w * .14, h * .8); c.lineTo(w * .3, h * .7); c.moveTo(w * .86, h * .8); c.lineTo(w * .7, h * .7);
                c.moveTo(w * .4, h * .22); c.lineTo(w * .46, h * .34); c.moveTo(w * .6, h * .22); c.lineTo(w * .54, h * .34); c.stroke();
            } else if (kind === "code") {
                c.beginPath(); c.moveTo(w * .34, h * .26); c.lineTo(w * .12, h * .5); c.lineTo(w * .34, h * .74);
                c.moveTo(w * .66, h * .26); c.lineTo(w * .88, h * .5); c.lineTo(w * .66, h * .74);
                c.moveTo(w * .56, h * .2); c.lineTo(w * .44, h * .8); c.stroke();
            }
        }
    }

    component LinkRow: Item {
        id: lr
        property string label
        property string icon
        property string tip
        signal clicked()
        width: parent ? parent.width : 280; height: 36
        VecIcon { id: lrIcon; x: 8; anchors.verticalCenter: parent.verticalCenter; kind: lr.icon; stroke: lrArea.containsMouse ? Theme.strong : Theme.muted3 }
        Text {
            x: 50; anchors.verticalCenter: parent.verticalCenter
            text: lr.label; font.pixelSize: Theme.px(15)
            color: lrArea.containsMouse ? Theme.strong : Theme.text
            font.underline: lrArea.containsMouse
        }
        MouseArea {
            id: lrArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
            onEntered: if (lr.tip) { const p = mapToGlobal(50, height); ui.showToolTip(p.x, p.y, lr.tip) }
            onExited: ui.hideToolTip()
            onClicked: { ui.hideToolTip(); lr.clicked() }
        }
    }

    component BlueButton: Rectangle {
        id: bb
        property string label
        signal clicked()
        width: parent ? parent.width : 260; height: 34; radius: 7
        color: bbArea.pressed ? Qt.darker(root.blue, 1.15) : bbArea.containsMouse ? root.blueHover : root.blue
        border.color: Theme.accentDown
        Text { anchors.centerIn: parent; text: bb.label; color: Theme.accentInk; font.pixelSize: Theme.px(14); font.bold: true }
        MouseArea { id: bbArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: bb.clicked() }
    }

    // Documento recente: scheda con l'anteprima, riga con l'anteprima o riga semplice (start.viewMode).
    component DocumentCard: Rectangle {
        id: row
        property var doc: ({})
        readonly property int mode: start.viewMode
        readonly property string thumb: start.thumbs[doc.path] || ""
        height: mode === 0 ? Math.round(width * 0.6) + 60 : mode === 1 ? 56 : 30
        radius: 6
        color: rowArea.containsMouse ? Theme.hover : mode === 0 ? Theme.raised : "transparent"
        border.color: mode !== 0 ? "transparent" : rowArea.containsMouse ? root.blue : Theme.separator
        opacity: doc.exists ? 1 : 0.55

        // Anteprima (scura come il disegno, in tutti i temi).
        Rectangle {
            id: thumbBox
            visible: row.mode !== 2
            x: row.mode === 0 ? 1 : 4
            y: row.mode === 0 ? 1 : 5
            width: row.mode === 0 ? row.width - 2 : 74
            height: row.mode === 0 ? Math.round(row.width * 0.6) : 46
            radius: row.mode === 0 ? 5 : 3
            color: "#212830"
            Image {
                anchors.fill: parent; anchors.margins: 2
                source: row.thumb
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                smooth: true; mipmap: true
            }
            Text {
                visible: row.thumb === "" && row.mode === 0
                anchors.centerIn: parent
                text: qsTr("Nessuna anteprima")
                color: "#aeb7c1"; font.pixelSize: Theme.px(11)
            }
        }
        // Tipo di file.
        Rectangle {
            x: row.mode === 0 ? 8 : row.mode === 1 ? 88 : 6
            y: row.mode === 0 ? thumbBox.height + 10 : (row.height - height) / 2
            width: kindText.implicitWidth + 10; height: 16; radius: 3
            color: row.doc.kind === "DWG" ? "#a8342a" : row.doc.kind === "DWT" ? "#7a5a12" : "#2f5d94"
            Text { id: kindText; anchors.centerIn: parent; text: row.doc.kind; color: "white"; font.pixelSize: Theme.px(9); font.bold: true }
        }
        Column {
            x: row.mode === 0 ? 8 + kindText.implicitWidth + 18 : row.mode === 1 ? 96 + kindText.implicitWidth + 10 : 24 + kindText.implicitWidth
            y: row.mode === 0 ? thumbBox.height + 8 : (row.height - height) / 2
            width: row.width - x - (row.mode === 2 ? 190 : 34)
            spacing: 2
            Text {
                width: parent.width
                text: row.doc.name
                textFormat: Text.PlainText
                color: Theme.strong; font.pixelSize: Theme.px(13); font.bold: row.mode !== 2
                elide: Text.ElideMiddle
            }
            Text {
                visible: row.mode !== 2
                width: parent.width
                text: !row.doc.exists ? qsTr("File non trovato") : row.mode === 0 ? row.doc.shortWhen : row.doc.when
                color: Theme.muted3; font.pixelSize: Theme.px(11)
                elide: Text.ElideRight
            }
        }
        Text {
            visible: row.mode === 2
            anchors.right: parent.right; anchors.rightMargin: 36; anchors.verticalCenter: parent.verticalCenter
            text: row.doc.exists ? row.doc.shortWhen : qsTr("File non trovato")
            color: Theme.muted; font.pixelSize: Theme.px(11)
        }

        MouseArea {
            id: rowArea
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            cursorShape: Qt.PointingHandCursor
            onEntered: { const p = mapToGlobal(mouseX + 12, mouseY + 18); ui.showToolTip(p.x, p.y, row.doc.folder + "\\" + row.doc.file) }
            onExited: ui.hideToolTip()
            onClicked: (mouse) => {
                ui.hideToolTip();
                if (mouse.button === Qt.RightButton) {
                    const p = mapToGlobal(mouse.x, mouse.y);
                    start.popupRecentMenu(row.doc.path, p.x, p.y);
                } else {
                    start.requestRecent(row.doc.path);
                }
            }
        }
        // Stella: i preferiti restano in cima.
        Item {
            visible: row.doc.pinned || rowArea.containsMouse || starArea.containsMouse
            x: row.width - 30
            y: row.mode === 0 ? thumbBox.height + 12 : (row.height - 24) / 2
            width: 24; height: 24
            VecIcon {
                anchors.centerIn: parent; width: 18; height: 18
                kind: row.doc.pinned ? "starOn" : "star"
                stroke: row.doc.pinned || starArea.containsMouse ? Theme.accentText : Theme.muted
            }
            MouseArea {
                id: starArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                onEntered: { const p = mapToGlobal(0, height + 2); ui.showToolTip(p.x, p.y, row.doc.pinned ? qsTr("Togli dai preferiti") : qsTr("Aggiungi ai preferiti: resta in cima")) }
                onExited: ui.hideToolTip()
                onClicked: { ui.hideToolTip(); start.togglePin(row.doc.path) }
            }
        }
    }

    // ---------------------------------------------------------------- colonna delle azioni

    // Finestra stretta: la colonna resta, i documenti occupano quello che rimane.
    readonly property bool showContent: width >= side.width + 340
    readonly property real gutter: width >= 1200 ? 48 : 24

    Rectangle {
        id: side
        width: Math.min(320, Math.max(250, root.width * 0.26))
        height: parent.height
        color: Theme.bar
        Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.separator }
        Flickable {
            anchors.fill: parent
            anchors.margins: 22
            contentHeight: sideColumn.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: sideColumn
                width: parent.width
                spacing: 10

                // Pianta quotata, disegnata qui.
                Canvas {
                    id: art
                    width: parent.width
                    height: Math.round(width * 0.62)
                    onWidthChanged: requestPaint()
                    onHeightChanged: requestPaint()
                    onPaint: {
                        const c = getContext("2d");
                        c.reset();
                        const w = width, h = height, x0 = w * .13, y0 = h * .08, pw = w * .83, ph = h * .7;
                        const line = (x1, y1, x2, y2) => { c.beginPath(); c.moveTo(x1, y1); c.lineTo(x2, y2); c.stroke(); };
                        c.lineJoin = "round"; c.lineCap = "round";
                        // Griglia di punti.
                        c.fillStyle = Theme.hoverBorder;
                        c.globalAlpha = .35;
                        for (let gx = 6; gx < w; gx += 16)
                            for (let gy = 6; gy < h; gy += 16)
                                c.fillRect(gx, gy, 1, 1);
                        c.globalAlpha = 1;
                        // Muri, tramezzi e porta.
                        c.strokeStyle = Theme.text; c.lineWidth = 2.6;
                        c.strokeRect(x0, y0, pw, ph);
                        c.lineWidth = 1.6;
                        const mx = x0 + pw * .56, my = y0 + ph * .52;
                        line(mx, y0, mx, y0 + ph * .28);
                        line(mx, my, mx, y0 + ph);
                        line(mx, my, x0 + pw, my);
                        c.strokeStyle = Theme.hoverBorder2; c.lineWidth = 1;
                        line(mx, my, mx - ph * .24, my);
                        c.beginPath(); c.arc(mx, my, ph * .24, Math.PI, Math.PI * 1.5); c.stroke();
                        // Impianto: quadro, linea e punti luce nel colore principale.
                        c.strokeStyle = Theme.accent; c.fillStyle = Theme.accent; c.lineWidth = 1.6;
                        const lx = x0 + pw * .28, ly = y0 + ph * .42, rx = x0 + pw * .78;
                        c.strokeRect(x0 + 5, y0 + ph - 21, 10, 16);
                        c.beginPath(); c.moveTo(x0 + 10, y0 + ph - 21); c.lineTo(x0 + 10, ly); c.lineTo(lx - 7, ly); c.stroke();
                        c.beginPath(); c.moveTo(lx + 7, ly); c.lineTo(rx, ly); c.lineTo(rx, y0 + ph * .28 + 7); c.stroke();
                        c.beginPath(); c.moveTo(rx, ly); c.lineTo(rx, y0 + ph * .76 - 7); c.stroke();
                        for (const q of [[lx, ly], [rx, y0 + ph * .28], [rx, y0 + ph * .76]]) {
                            c.beginPath(); c.arc(q[0], q[1], 7, 0, Math.PI * 2); c.stroke();
                            line(q[0] - 5, q[1] - 5, q[0] + 5, q[1] + 5);
                            line(q[0] - 5, q[1] + 5, q[0] + 5, q[1] - 5);
                        }
                        // Quote con le stanghette.
                        c.strokeStyle = Theme.muted; c.fillStyle = Theme.muted; c.lineWidth = 1;
                        const dy = y0 + ph + h * .11, dx = x0 - w * .07;
                        line(x0, dy, x0 + pw, dy);
                        line(dx, y0, dx, y0 + ph);
                        for (const qx of [x0, mx, x0 + pw]) { line(qx, dy - 6, qx, dy + 6); line(qx - 4, dy + 4, qx + 4, dy - 4); }
                        for (const qy of [y0, y0 + ph]) { line(dx - 6, qy, dx + 6, qy); line(dx - 4, qy + 4, dx + 4, qy - 4); }
                        c.font = "10px 'Segoe UI'"; c.textAlign = "center";
                        c.fillText("5,60", (x0 + mx) / 2, dy - 4);
                        c.fillText("4,40", (mx + x0 + pw) / 2, dy - 4);
                        c.save(); c.translate(dx - 4, y0 + ph / 2); c.rotate(-Math.PI / 2); c.fillText("6,00", 0, 0); c.restore();
                    }
                }

                BlueButton { height: 40; label: qsTr("Nuovo disegno"); onClicked: start.requestNew() }
                // Modello del disegno nuovo.
                Rectangle {
                    id: templateBar
                    width: parent.width
                    height: 36
                    radius: 6
                    color: tplArea.containsMouse ? Theme.hover : Theme.field
                    border.color: tplArea.containsMouse ? Theme.hoverBorder2 : Theme.fieldBorder
                    VecIcon { x: 8; anchors.verticalCenter: parent.verticalCenter; width: 20; height: 20; kind: "template"; stroke: Theme.muted3 }
                    Text {
                        x: 36; width: parent.width - 64; anchors.verticalCenter: parent.verticalCenter
                        text: start.templateName; color: Theme.text; font.pixelSize: Theme.px(13); elide: Text.ElideRight
                    }
                    Text { anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; text: "▾"; color: Theme.muted; font.pixelSize: Theme.px(12) }
                    MouseArea {
                        id: tplArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onEntered: { const p = mapToGlobal(0, height + 4); ui.showToolTip(p.x, p.y, qsTr("Modello da cui parte il disegno nuovo")) }
                        onExited: ui.hideToolTip()
                        onClicked: { ui.hideToolTip(); const p = templateBar.mapToGlobal(0, templateBar.height); start.popupTemplates(p.x, p.y, templateBar.width) }
                    }
                }
                Item { width: 1; height: 2 }
                Column {
                    width: parent.width
                    LinkRow { label: qsTr("Apri file..."); icon: "folder"; tip: qsTr("Apre un disegno DWG, DXF o un modello DWT"); onClicked: start.requestOpen() }
                    LinkRow { label: qsTr("Apri più file..."); icon: "files"; tip: qsTr("Sceglie più disegni insieme: ognuno in una scheda"); onClicked: start.requestOpenMany() }
                    LinkRow { label: qsTr("Cartella dei modelli..."); icon: "template"; tip: qsTr("I modelli (.dwt, .dwg, .dxf) messi qui compaiono nell'elenco Modelli"); onClicked: start.openTemplatesFolder() }
                }
                Rectangle { width: parent.width; height: 1; color: Theme.separator }
                Column {
                    width: parent.width
                    LinkRow { label: qsTr("Segnala un problema"); icon: "bug"; tip: qsTr("Apre le segnalazioni su GitHub: sono pubbliche, non allegare disegni riservati"); onClicked: start.openLink("https://github.com/SamuDiPi/CartesioCAD/issues") }
                    LinkRow { label: qsTr("Progetto open source"); icon: "code"; tip: qsTr("Codice, novità e versioni nuove su GitHub"); onClicked: start.openLink("https://github.com/SamuDiPi/CartesioCAD") }
                }
                Text {
                    x: 8
                    width: parent.width - 8
                    text: qsTr("CartesioCAD %1, software libero (GPL-3)").arg(start.version)
                    color: Theme.muted; font.pixelSize: Theme.px(11); elide: Text.ElideRight
                }
            }
        }
    }

    // ---------------------------------------------------------------- contenuto: documenti o comandi da provare

    Item {
        id: content
        visible: root.showContent
        x: side.width + root.gutter
        y: 26
        width: parent.width - x - root.gutter
        height: parent.height - y - 14

        // Scelta fra documenti e comandi.
        Row {
            id: tabsRow
            spacing: 6
            Repeater {
                model: [qsTr("Documenti"), qsTr("Primi passi")]
                delegate: Rectangle {
                    id: pageTab
                    required property string modelData
                    required property int index
                    readonly property bool active: start.page === index
                    width: pageText.implicitWidth + 28
                    height: 34
                    radius: 7
                    color: active ? Theme.checked : pageArea.containsMouse ? Theme.hover : "transparent"
                    Text {
                        id: pageText
                        anchors.centerIn: parent
                        text: pageTab.modelData
                        color: pageTab.active || pageArea.containsMouse ? Theme.strong : Theme.muted2
                        font.pixelSize: Theme.px(15); font.bold: pageTab.active
                    }
                    MouseArea { id: pageArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: start.page = pageTab.index }
                }
            }
        }

        // ------------------------------------------------------------ documenti
        Item {
            id: docs
            visible: start.page === 0
            anchors.top: tabsRow.bottom; anchors.topMargin: 16
            anchors.bottom: parent.bottom
            width: parent.width
            property string filter: ""

            // Gruppi nell'ordine dei documenti, con i soli documenti che corrispondono al filtro (nome o cartella).
            readonly property var groups: {
                const words = docs.filter.toLowerCase().split(" ").filter((w) => w.length > 0)
                const out = []
                for (const item of start.recent) {
                    const text = (item.file + " " + item.folder).toLowerCase()
                    if (!words.every((w) => text.indexOf(w) >= 0))
                        continue
                    if (out.length === 0 || out[out.length - 1].name !== item.group)
                        out.push({ name: item.group, items: [] })
                    out[out.length - 1].items.push(item)
                }
                return out
            }

            Rectangle {
                id: filterBox
                visible: start.recent.length > 0
                width: Math.min(340, parent.width - viewBar.width - 12)
                height: 32
                radius: 6
                color: Theme.field
                border.color: filterInput.activeFocus ? Theme.accent : Theme.fieldBorder
                TextInput {
                    id: filterInput
                    x: 10
                    width: parent.width - 40
                    anchors.verticalCenter: parent.verticalCenter
                    activeFocusOnTab: true
                    color: Theme.text
                    selectionColor: Theme.selection
                    selectByMouse: true
                    clip: true
                    font.pixelSize: Theme.px(13)
                    onTextChanged: docs.filter = text
                    Keys.onEscapePressed: text = ""
                    Text {
                        visible: filterInput.text.length === 0
                        text: qsTr("Filtra per nome o cartella")
                        color: Theme.muted
                        font: filterInput.font
                    }
                }
                Text {
                    visible: filterInput.text.length > 0
                    anchors.right: parent.right; anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: "✕"; color: Theme.muted; font.pixelSize: Theme.px(11)
                    MouseArea { anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor; onClicked: filterInput.text = "" }
                }
            }

            // Modo di vista.
            Row {
                id: viewBar
                anchors.right: parent.right
                anchors.verticalCenter: filterBox.verticalCenter
                spacing: 4
                visible: start.recent.length > 0
                Repeater {
                    model: [{ kind: "viewLarge", tip: qsTr("Schede con l'anteprima") }, { kind: "viewSmall", tip: qsTr("Righe con l'anteprima") }, { kind: "viewList", tip: qsTr("Elenco") }]
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        width: 30; height: 28; radius: 5
                        color: start.viewMode === index ? Theme.checked : vArea.containsMouse ? Theme.hover : "transparent"
                        VecIcon { anchors.centerIn: parent; width: 18; height: 18; kind: modelData.kind; stroke: start.viewMode === index ? Theme.strong : Theme.muted2 }
                        MouseArea {
                            id: vArea; anchors.fill: parent; hoverEnabled: true
                            onEntered: { const p = mapToGlobal(0, height + 2); ui.showToolTip(p.x, p.y, modelData.tip) }
                            onExited: ui.hideToolTip()
                            onClicked: start.viewMode = index
                        }
                    }
                }
            }

            Text {
                visible: docs.groups.length === 0
                y: start.recent.length === 0 ? 8 : filterBox.height + 24
                width: parent.width; wrapMode: Text.WordWrap
                text: start.recent.length === 0 ? qsTr("Nessun documento recente: i disegni aperti compariranno qui, con la loro anteprima.")
                                                : qsTr("Nessun documento corrisponde al filtro.")
                color: Theme.muted2; font.pixelSize: Theme.px(14)
            }

            Flickable {
                id: list
                anchors.top: filterBox.bottom; anchors.topMargin: 10
                anchors.bottom: parent.bottom
                width: parent.width
                contentHeight: groupColumn.height + 10
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                Column {
                    id: groupColumn
                    width: list.width - 14
                    spacing: 8
                    Repeater {
                        model: docs.groups
                        delegate: Column {
                            id: group
                            required property var modelData
                            width: groupColumn.width
                            spacing: 6
                            Text { topPadding: 8; text: group.modelData.name; color: Theme.muted2; font.pixelSize: Theme.px(12); font.bold: true }
                            Flow {
                                id: flow
                                width: parent.width
                                spacing: start.viewMode === 0 ? 14 : 2
                                readonly property int perRow: Math.max(1, Math.floor((width + 14) / 214))
                                readonly property real cardWidth: start.viewMode === 0 ? Math.floor((width - (perRow - 1) * 14) / perRow) : width
                                Repeater {
                                    model: group.modelData.items
                                    delegate: DocumentCard {
                                        required property var modelData
                                        doc: modelData
                                        width: Math.min(flow.cardWidth, start.viewMode === 0 ? 280 : flow.width)
                                    }
                                }
                            }
                        }
                    }
                }
            }
            // Barra di scorrimento sottile.
            Rectangle {
                visible: list.contentHeight > list.height
                anchors.right: parent.right
                y: list.y + list.visibleArea.yPosition * list.height
                width: 5; radius: 2
                height: Math.max(30, list.visibleArea.heightRatio * list.height)
                color: Theme.hoverBorder
            }
        }

        // ------------------------------------------------------------ primi passi
        Flickable {
            id: learnFlick
            visible: start.page === 1
            anchors.top: tabsRow.bottom; anchors.topMargin: 16
            anchors.bottom: parent.bottom
            width: parent.width
            contentHeight: learnCol.height + 30
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: learnCol
                width: learnFlick.width
                spacing: 14
                Text {
                    width: parent.width; wrapMode: Text.WordWrap
                    text: qsTr("I comandi si scrivono nella riga di comando, con i nomi inglesi (LINE, TRIM...) "
                               + "o con quelli italiani dove ci sono. Clicca un comando per provarlo: se non c'è un disegno aperto ne "
                               + "parte uno nuovo.")
                    color: Theme.muted3; font.pixelSize: Theme.px(14)
                }
                Flow {
                    width: parent.width
                    spacing: 16
                    Repeater {
                        model: [
                            { title: qsTr("Disegnare"), text: qsTr("Linee, polilinee, cerchi, archi, rettangoli e tratteggi."), cmds: ["LINE", "PLINE", "CIRCLE", "ARC", "RECTANG", "HATCH"] },
                            { title: qsTr("Modificare"), text: qsTr("Spostare, copiare, ruotare, tagliare, fare offset e raccordi."), cmds: ["MOVE", "COPY", "ROTATE", "TRIM", "OFFSET", "FILLET"] },
                            { title: qsTr("Annotare"), text: qsTr("Testi, quote, direttrici e tabelle."), cmds: ["TEXT", "MTEXT", "DIMLINEAR", "QDIM", "MLEADER", "TABLE"] },
                            { title: qsTr("Organizzare"), text: qsTr("Layer, blocchi, riferimenti esterni e ordine di visualizzazione."), cmds: ["LAYER", "BLOCK", "INSERT", "XREF", "DRAWORDER", "GROUP"] },
                            { title: qsTr("Stampare"), text: qsTr("Stampa in PDF o su stampante, impostazioni di pagina, tabelle stili CTB."), cmds: ["PLOT", "PAGESETUP", "PUBLISH", "STYLESMANAGER"] },
                            { title: qsTr("Cercare e selezionare"), text: qsTr("Trova e sostituisci testi, selezione rapida, informazioni sugli oggetti."), cmds: ["FIND", "QSELECT", "SELECTSIMILAR", "LIST"] }
                        ]
                        delegate: Rectangle {
                            id: card
                            required property var modelData
                            readonly property int perRow: learnCol.width >= 3 * 260 + 32 ? 3 : learnCol.width >= 2 * 260 + 16 ? 2 : 1
                            width: Math.floor((learnCol.width - (perRow - 1) * 16) / perRow) - 1
                            height: cardCol.height + 30
                            color: Theme.bar
                            border.color: Theme.hoverBorder
                            Column {
                                id: cardCol
                                x: 16; y: 14; width: parent.width - 32
                                spacing: 6
                                Text { text: card.modelData.title; color: Theme.strong; font.pixelSize: Theme.px(16); font.bold: true }
                                Text { width: parent.width; wrapMode: Text.WordWrap; text: card.modelData.text; color: Theme.muted3; font.pixelSize: Theme.px(13) }
                                Item { width: 1; height: 4 }
                                Flow {
                                    width: parent.width; spacing: 6
                                    Repeater {
                                        model: card.modelData.cmds
                                        delegate: Rectangle {
                                            required property string modelData
                                            width: cmdText.width + 16; height: 24; radius: 2
                                            color: cmdArea.containsMouse ? root.blue : Theme.hover
                                            Text { id: cmdText; anchors.centerIn: parent; text: parent.modelData; color: cmdArea.containsMouse ? Theme.accentInk : Theme.strong; font.pixelSize: Theme.px(12); font.family: "Consolas" }
                                            MouseArea { id: cmdArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: start.runCommand(parent.modelData) }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                Item { width: 1; height: 6 }
                Row {
                    spacing: 16
                    Rectangle {
                        width: helpLabel.implicitWidth + 28; height: 34; radius: 7
                        color: helpArea.containsMouse ? root.blueHover : root.blue
                        Text { id: helpLabel; anchors.centerIn: parent; text: qsTr("Guida dei comandi (AIUTO)"); color: Theme.accentInk; font.pixelSize: Theme.px(14); font.bold: true }
                        MouseArea { id: helpArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: start.runCommand("AIUTO") }
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Suggerimento: F2 apre la cronologia dei comandi, Esc annulla il comando in corso.")
                        color: Theme.muted2; font.pixelSize: Theme.px(13)
                    }
                }
            }
        }
    }
}
