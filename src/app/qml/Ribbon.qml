// Barra multifunzione di CartesioCAD: accesso rapido, schede e pannelli (modello: Ribbon in C++).
import QtQuick
import CartesioCAD

Rectangle {
    id: root
    color: Theme.window
    readonly property int headerHeight: 41
    readonly property int expandedHeight: 140   // come Ribbon::kHeight
    property int currentTab: 0
    onCurrentTabChanged: scheduleFit()

    readonly property int rowHeight: 32

    FontMetrics { id: labelMetrics; font.pixelSize: Theme.px(12) }

    // Larghezza di un pulsante con il nome o con la sola icona.
    function buttonWidth(action, named) {
        if (!action)
            return 0
        const arrow = action.hasMenu ? 12 : 0
        return named ? Math.ceil(labelMetrics.advanceWidth(action.shortText)) + 36 + arrow : 30 + arrow
    }
    // Larghezza di una griglia di due righe riempita per colonne.
    function gridWidth(actions, named) {
        let total = 0
        for (let i = 0; i < actions.length; i += 2)
            total += Math.max(buttonWidth(actions[i], named), buttonWidth(actions[i + 1], named)) + (i > 0 ? 2 : 0)
        return total
    }

    // Se i pannelli non ci stanno, i meno importanti (a parità quelli più a destra) si chiudono in un pulsante con il
    // nome e il menu dei comandi, e altri mostrano solo le icone. Due pannelli chiusi vicini stanno uno sopra l'altro,
    // sulle due righe. Fra le combinazioni che ci stanno si prende quella che toglie meno ai più importanti.
    function scheduleFit() { fitTimer.restart() }
    Timer {
        id: fitTimer
        interval: 0
        onTriggered: root.fitPanels()
    }
    // Posizione di ogni pannello con questi livelli; restituisce la larghezza di tutta la barra.
    function place(items, widths, levels, apply) {
        let x = 0
        for (let i = 0; i < items.length; ++i) {
            if (levels[i] < 2) {
                if (apply) {
                    items[i].x = x
                    items[i].lower = false
                }
                x += widths[i][levels[i]]
                continue
            }
            const pair = i + 1 < items.length && levels[i + 1] === 2
            if (apply) {
                items[i].x = x
                items[i].lower = false
                if (pair) {
                    items[i + 1].x = x
                    items[i + 1].lower = true
                }
            }
            x += pair ? Math.max(widths[i][2], widths[i + 1][2]) : widths[i][2]
            if (pair)
                ++i
        }
        return x
    }
    function fitPanels() {
        const items = []
        for (let i = 0; i < panelRepeater.count; ++i) {
            const it = panelRepeater.itemAt(i)
            if (it)
                items.push(it)
        }
        const widths = items.map((it) => [it.fullWidth, it.compactWidth, it.collapsedWidth])
        const first = ribbon.mode === 1 ? 1 : 0   // solo icone: i nomi non compaiono mai
        const levels = items.map(() => first)
        const available = panels.width
        const fits = () => place(items, widths, levels, false) <= available
        // Al quadrato: meglio chiudere più gruppi secondari che togliere i nomi a uno principale.
        const weight = (i) => Math.pow((items[i].model ? items[i].model.priority : 0) + 1, 2)
        const order = items.map((it, i) => i)
        order.sort((a, b) => weight(a) - weight(b) || b - a)
        // I primi `closed` (i meno importanti) chiusi, i `compact` dopo con le sole icone. Chiudere toglie più del
        // doppio che nascondere i nomi.
        let best = null
        for (let closed = 0; closed <= order.length; ++closed) {
            for (let compact = 0; closed + compact <= order.length; ++compact) {
                let loss = 0
                for (let k = 0; k < order.length; ++k) {
                    levels[order[k]] = k < closed ? 2 : k < closed + compact ? 1 : first
                    loss += [0, 1, 2.2][levels[order[k]]] * weight(order[k])
                }
                if ((best === null || loss < best.loss) && fits())
                    best = { loss: loss, levels: levels.slice() }
            }
        }
        for (let i = 0; i < levels.length; ++i)
            levels[i] = best ? best.levels[i] : 2
        // Lo spazio rimasto va ai pannelli più importanti: si riaprono quanto possibile.
        for (let k = order.length - 1; k >= 0; --k) {
            const i = order[k]
            for (let level = first; level < levels[i]; ++level) {
                const before = levels[i]
                levels[i] = level
                if (fits())
                    break
                levels[i] = before
            }
        }
        for (let i = 0; i < items.length; ++i)
            items[i].level = levels[i]
        panelRow.width = place(items, widths, levels, true)
    }
    // Schede contestuali (Editor di testo): la barra le seleziona quando compaiono.
    Connections {
        target: ribbon
        function onSelectedTabChanged() { root.currentTab = ribbon.selectedTab }
        function onModeChanged() { root.scheduleFit() }
    }

    // ---------------------------------------------------------------- componenti

    // Suggerimento nativo dopo una breve sosta del mouse.
    component TipArea: MouseArea {
        id: area
        property string tip: ""
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton
        Timer {
            id: tipTimer
            interval: 650
            onTriggered: {
                const p = area.mapToGlobal(area.mouseX + 12, area.mouseY + 18)
                ui.showToolTip(p.x, p.y, area.tip)
            }
        }
        onEntered: tipTimer.restart()
        onExited: { tipTimer.stop(); ui.hideToolTip() }
        onPressed: { tipTimer.stop(); ui.hideToolTip() }
    }

    // Sfondo dei pulsanti: evidenziato al passaggio, color corallo scuro se premuto o spuntato.
    component ButtonFrame: Rectangle {
        property bool hovered: false
        property bool down: false
        property bool checked: false
        radius: 6
        color: down || checked ? Theme.checked : (hovered ? Theme.hover : "transparent")
        border.color: down || checked ? Theme.accent : "transparent"
    }

    // Cornice arancione dei percorsi guidati sul pulsante da usare.
    component GuideFrame: Rectangle {
        property var action
        anchors.fill: parent
        anchors.margins: -2
        radius: 3
        color: "transparent"
        border.color: Theme.guide
        border.width: 2.5
        visible: ribbon.highlight !== "" && action && action.shortText === ribbon.highlight
        SequentialAnimation on opacity {
            running: visible
            loops: Animation.Infinite
            NumberAnimation { to: 0.25; duration: 550 }
            NumberAnimation { to: 1.0; duration: 550 }
        }
    }

    // Pulsante: icona 20 px, nome facoltativo, freccia del menu.
    component ToolButton: Item {
        id: tool
        property var action
        property bool named: true
        width: root.buttonWidth(action, named)
        height: root.rowHeight
        opacity: action && action.enabled ? 1 : 0.45
        ButtonFrame {
            anchors.fill: parent
            hovered: area.containsMouse
            down: area.pressed
            checked: tool.action && tool.action.checked
        }
        GuideFrame { action: tool.action; z: 5 }
        Image {
            id: toolIcon
            x: Math.min(5, (tool.width - width) / 2)
            anchors.verticalCenter: parent.verticalCenter
            source: tool.action ? tool.action.icon : ""
            sourceSize: Qt.size(20, 20)
            width: 20; height: 20
        }
        Text {
            visible: tool.named
            x: 30
            anchors.verticalCenter: parent.verticalCenter
            text: tool.action ? tool.action.shortText : ""
            color: Theme.text
            font.pixelSize: Theme.px(12)
        }
        Text {
            visible: tool.action && tool.action.hasMenu
            anchors.right: parent.right
            anchors.rightMargin: 4
            anchors.verticalCenter: parent.verticalCenter
            text: "▾"
            color: Theme.muted
            font.pixelSize: Theme.px(11)
        }
        TipArea {
            id: area
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            tip: tool.action ? tool.action.tooltip : ""
            onClicked: (mouse) => {
                if (!tool.action)
                    return
                if (mouse.button === Qt.RightButton) {
                    const at = mapToGlobal(mouse.x, mouse.y)
                    ribbon.actionMenu(tool.action, at.x, at.y)
                    return
                }
                // Con un menu: la freccia lo apre, il resto esegue il comando.
                if (tool.action.hasMenu && mouse.x > tool.width - 18) {
                    const p = tool.mapToGlobal(0, tool.height)
                    tool.action.popup(p.x, p.y)
                } else {
                    tool.action.trigger()
                    ribbon.closeFloating()
                }
            }
        }
    }

    // Pulsanti su due righe, riempite per colonne.
    component ToolGrid: Grid {
        id: toolGrid
        property var actions: []
        property bool named: true
        rows: 2
        flow: Grid.TopToBottom
        columnSpacing: 2
        rowSpacing: 2
        Repeater {
            model: toolGrid.actions
            delegate: ToolButton {
                required property var modelData
                action: modelData
                named: toolGrid.named
            }
        }
    }

    // Elenco a discesa (layer, colore, tipo e spessore di linea): si apre come menu.
    component Combo: Item {
        id: combo
        property var model
        width: model ? model.width : 160
        height: root.rowHeight
        opacity: model && model.enabled ? 1 : 0.45
        Rectangle {
            anchors.fill: parent
            anchors.topMargin: 2
            anchors.bottomMargin: 2
            radius: 6
            color: Theme.field
            border.color: comboArea.containsMouse ? Theme.hoverBorder2 : Theme.fieldBorder
        }
        Row {
            x: 5
            spacing: 6
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 22
            clip: true
            Image {
                visible: source != ""
                source: combo.model ? combo.model.currentIcon : ""
                sourceSize: Qt.size(combo.model ? combo.model.iconWidth : 16, 16)
                width: combo.model ? combo.model.iconWidth : 16
                height: 16
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                text: combo.model ? combo.model.currentText : ""
                color: Theme.text
                font.pixelSize: Theme.px(12)
                elide: Text.ElideRight
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        Text {
            text: "▾"
            color: Theme.muted
            anchors.right: parent.right
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
        }
        TipArea {
            id: comboArea
            anchors.fill: parent
            tip: combo.model ? combo.model.tooltip : ""
            onClicked: {
                const p = combo.mapToGlobal(0, combo.height)
                combo.model.popup(p.x, p.y)
            }
        }
    }

    // Un pannello: due righe di comandi e il titolo in basso.
    component Panel: Item {
        id: panel
        property var model
        property int level: 0   // 0 con i nomi, 1 solo icone, 2 chiuso: un pulsante che apre il menu con i comandi
        property bool lower: false   // chiuso, nella riga in basso
        // Gruppi di comandi, nell'ordine: con il nome, solo icone, elenchi a discesa. Le colonne vicine dello stesso
        // tipo si uniscono, così riempiono tutte e due le righe. I comandi nascosti non contano.
        readonly property var groups: {
            const out = []
            const add = (kind, actions) => {
                const shown = actions.filter((a) => a && a.visible)
                if (shown.length === 0)
                    return
                const last = out[out.length - 1]
                if (last && last.kind === kind)
                    last.actions = last.actions.concat(shown)
                else
                    out.push({ kind: kind, actions: shown, combos: [] })
            }
            for (const c of (panel.model ? panel.model.columns : [])) {
                if (c.kind === "large") {
                    add("named", [c.action])
                } else if (c.kind === "small") {
                    add(c.showText ? "named" : "icons", Array.from(c.actions))
                } else {
                    const below = []
                    for (const line of c.rows)
                        for (const a of line)
                            below.push(a)
                    const combos = Array.from(c.combos)
                    // Un solo elenco: i suoi comandi stanno sotto, in una riga; altrimenti accanto, su due righe.
                    out.push({ kind: "combos", combos: combos, actions: combos.length === 1 ? below : [] })
                    if (combos.length > 1)
                        add("icons", below)
                }
            }
            return out
        }
        function groupWidth(g, named) {
            if (g.kind !== "combos")
                return root.gridWidth(g.actions, named && g.kind === "named")
            let combos = 0
            for (let i = 0; i < g.combos.length; i += 2)
                combos += Math.max(g.combos[i].width, g.combos[i + 1] ? g.combos[i + 1].width : 0) + (i > 0 ? 4 : 0)
            let below = 0
            for (const a of g.actions)
                below += a.visible ? root.buttonWidth(a, false) - 6 : 0
            return Math.max(combos, below)
        }
        function contentWidth(named) {
            let total = 0
            for (let i = 0; i < panel.groups.length; ++i)
                total += panel.groupWidth(panel.groups[i], named) + (i > 0 ? content.spacing : 0)
            return total
        }
        readonly property int collapsedWidth: Math.ceil(collapsedLabel.implicitWidth) + 46
        readonly property int hintWidth: hintText.visible ? Math.ceil(hintText.implicitWidth) + 12 : 0
        readonly property int fullWidth: Math.max(contentWidth(true), Math.ceil(titleText.implicitWidth), hintWidth) + 17
        readonly property int compactWidth: Math.max(contentWidth(false), Math.ceil(titleText.implicitWidth), hintWidth) + 17
        width: level === 2 ? collapsedWidth : level === 1 ? compactWidth : fullWidth
        onCollapsedWidthChanged: root.scheduleFit()
        height: parent ? parent.height : 98
        onFullWidthChanged: root.scheduleFit()
        onCompactWidthChanged: root.scheduleFit()
        Item {
            id: collapsedButton
            visible: panel.level === 2
            x: 6
            y: panel.lower ? 6 + root.rowHeight + 2 : 6
            width: collapsedLabel.implicitWidth + 38
            height: root.rowHeight
            ButtonFrame {
                anchors.fill: parent
                hovered: collapsedArea.containsMouse
                down: collapsedArea.pressed
            }
            Image {
                source: panel.model ? panel.model.icon : ""
                sourceSize: Qt.size(20, 20)
                width: 20; height: 20
                x: 5
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                id: collapsedLabel
                text: (panel.model ? panel.model.title : "") + " \u25BE"
                color: Theme.text
                font.pixelSize: Theme.px(12)
                x: 30
                anchors.verticalCenter: parent.verticalCenter
            }
            TipArea {
                id: collapsedArea
                anchors.fill: parent
                tip: panel.model ? panel.model.title : ""
                onClicked: {
                    const p = collapsedButton.mapToGlobal(0, collapsedButton.height)
                    panel.model.popup(p.x, p.y)
                }
            }
        }
        Row {
            id: content
            visible: panel.level < 2
            x: 8
            y: 6
            spacing: 6
            Repeater {
                model: panel.groups
                delegate: Loader {
                    id: groupLoader
                    required property var modelData
                    sourceComponent: modelData.kind === "combos" ? comboGroup : toolGroup
                    Component {
                        id: toolGroup
                        ToolGrid {
                            actions: groupLoader.modelData.actions
                            named: groupLoader.modelData.kind === "named" && panel.level === 0
                        }
                    }
                    Component {
                        id: comboGroup
                        Column {
                            spacing: 2
                            Grid {
                                rows: 2
                                flow: Grid.TopToBottom
                                columnSpacing: 4
                                rowSpacing: 2
                                Repeater {
                                    model: groupLoader.modelData.combos
                                    delegate: Combo {
                                        required property var modelData
                                        model: modelData
                                    }
                                }
                            }
                            Row {
                                visible: groupLoader.modelData.actions.length > 0
                                Repeater {
                                    model: groupLoader.modelData.actions
                                    delegate: ToolButton {
                                        required property var modelData
                                        visible: modelData && modelData.visible
                                        action: modelData
                                        named: false
                                        width: root.buttonWidth(modelData, false) - 6
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        Text {
            id: hintText
            visible: panel.level < 2 && panel.groups.length === 0 && text.length > 0
            x: 14
            y: 24
            text: panel.model ? panel.model.hint : ""
            color: Theme.muted
            font.pixelSize: Theme.px(12)
        }
        Text {
            id: titleText
            visible: panel.level < 2
            x: 14
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 4
            text: panel.model ? panel.model.title : ""
            color: Theme.muted
            font.pixelSize: Theme.px(11)
        }
        Rectangle {
            visible: panel.level < 2
            anchors.right: parent.right
            y: 10
            width: 1
            height: parent.height - 20
            color: Theme.separator
        }
    }

    // ---------------------------------------------------------------- testata: logo, accesso rapido, schede, guida

    Rectangle {
        id: header
        width: parent.width
        height: root.headerHeight
        color: Theme.bar
        Row {
            id: quickRow
            x: 8
            spacing: 2
            anchors.verticalCenter: parent.verticalCenter
            Rectangle {
                width: 32; height: 32
                radius: 7
                color: appArea.containsMouse ? Theme.accentHover : Theme.accent
                Image {
                    anchors.centerIn: parent
                    source: ribbon.appAction ? ribbon.appAction.icon : ""
                    sourceSize: Qt.size(22, 22)
                }
                TipArea {
                    id: appArea
                    anchors.fill: parent
                    tip: qsTr("Menu dell'applicazione")
                    onClicked: {
                        const p = parent.mapToGlobal(0, parent.height)
                        ribbon.appAction.popup(p.x, p.y)
                    }
                }
            }
            Item { width: 4; height: 1 }
            Repeater {
                model: ribbon.quickActions
                delegate: ToolButton {
                    required property var modelData
                    visible: modelData && modelData.visible
                    action: modelData
                    named: false
                }
            }
        }
        // Le schede scorrono con la rotella se la finestra è stretta.
        Flickable {
            id: tabFlick
            anchors.left: quickRow.right
            anchors.leftMargin: 10
            height: parent.height
            width: Math.max(0, Math.min(tabRow.width, searchBox.x - x - 10))
            contentWidth: tabRow.width
            contentHeight: height
            clip: true
            flickableDirection: Flickable.HorizontalFlick
            boundsBehavior: Flickable.StopAtBounds
            WheelHandler {
                orientation: Qt.Vertical
                property: "contentX"
                rotationScale: -3
            }
            // La scheda scelta resta visibile.
            function showTab(item) {
                if (item.x < contentX)
                    contentX = item.x
                else if (item.x + item.width > contentX + width)
                    contentX = item.x + item.width - width
            }
            Row {
                id: tabRow
                height: tabFlick.height
                Repeater {
                    model: ribbon.tabs
                    delegate: Rectangle {
                        id: tabItem
                        required property var modelData
                        required property int index
                        readonly property bool current: index === root.currentTab
                        width: tabText.implicitWidth + 26
                        height: parent.height
                        color: tabArea.containsMouse && !current ? Theme.tabHover : "transparent"
                        onCurrentChanged: if (current) tabFlick.showTab(tabItem)
                        // Scheda contestuale: sfondo corallo scuro, come la scheda di un editor aperto.
                        Rectangle {
                            visible: tabItem.modelData.contextual === true
                            anchors.fill: parent
                            anchors.margins: 5
                            radius: 6
                            color: Theme.checked
                        }
                        Rectangle {
                            visible: tabItem.current
                            anchors.bottom: parent.bottom
                            width: parent.width; height: 2
                            color: Theme.accent
                        }
                        Text {
                            id: tabText
                            anchors.centerIn: parent
                            text: tabItem.modelData.title
                            color: tabItem.current || tabItem.modelData.contextual === true ? Theme.strong : Theme.muted2
                            font.pixelSize: Theme.px(13)
                        }
                        MouseArea {
                            id: tabArea
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: { root.currentTab = tabItem.index; ribbon.tabClicked(tabItem.index) }
                        }
                    }
                }
            }
        }
        Text {
            anchors.left: tabFlick.right
            anchors.leftMargin: 16
            anchors.right: searchBox.left
            anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            visible: width > 90
            text: ribbon.title
            color: Theme.muted
            font.pixelSize: Theme.px(12)
            horizontalAlignment: Text.AlignRight
            elide: Text.ElideMiddle
        }
        // Ricerca dei comandi: nelle finestre strette resta la sola lente.
        Rectangle {
            id: searchBox
            readonly property bool wide: root.width >= 1400
            anchors.right: closeButton.left
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            width: wide ? 210 : 32
            height: 28
            radius: 7
            color: searchArea.containsMouse ? Theme.hover : wide ? Theme.field : "transparent"
            border.color: searchArea.containsMouse ? Theme.hoverBorder2 : wide ? Theme.fieldBorder : "transparent"
            Image {
                x: 7
                anchors.verticalCenter: parent.verticalCenter
                source: ribbon.searchAction ? ribbon.searchAction.icon : ""
                sourceSize: Qt.size(18, 18)
                width: 18; height: 18
            }
            Text {
                visible: searchBox.wide
                x: 32
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Cerca un comando")
                color: Theme.muted
                font.pixelSize: Theme.px(12)
            }
            TipArea {
                id: searchArea
                anchors.fill: parent
                tip: ribbon.searchAction ? ribbon.searchAction.tooltip : ""
                onClicked: ribbon.searchAction.trigger()
            }
        }
        // Chiude la barra alle sole schede, o la riapre.
        Rectangle {
            id: closeButton
            anchors.right: helpButton.left
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            width: 28; height: 28
            radius: 7
            color: closeArea.containsMouse ? Theme.hover : "transparent"
            Text { anchors.centerIn: parent; text: ribbon.mode === 2 ? "▾" : "▴"; color: Theme.muted3; font.pixelSize: Theme.px(13) }
            TipArea {
                id: closeArea
                anchors.fill: parent
                tip: ribbon.mode === 2 ? qsTr("Tieni aperta la barra dei comandi") : qsTr("Chiudi la barra: i comandi si aprono cliccando una scheda")
                onClicked: ribbon.toggleClosed()
            }
        }
        // Guida (F1): sempre lì, si apre solo se la si chiede.
        Rectangle {
            id: helpButton
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            width: helpRow.implicitWidth + 20
            height: 28
            radius: 7
            color: helpArea.containsMouse ? Theme.hover : "transparent"
            border.color: helpArea.containsMouse ? Theme.hoverBorder2 : Theme.hoverBorder
            Row {
                id: helpRow
                anchors.centerIn: parent
                spacing: 6
                Text { text: "?"; color: Theme.accent; font.pixelSize: Theme.px(13); font.bold: true }
                Text { text: qsTr("Guida"); color: Theme.muted3; font.pixelSize: Theme.px(12); anchors.verticalCenter: parent.verticalCenter }
            }
            MouseArea {
                id: helpArea
                anchors.fill: parent
                hoverEnabled: true
                onEntered: { const p = mapToGlobal(0, height + 2); ui.showToolTip(p.x, p.y, qsTr("Percorsi guidati e manuale di tutte le funzioni (F1)")) }
                onExited: ui.hideToolTip()
                onClicked: { ui.hideToolTip(); ribbon.requestHelp() }
            }
        }
    }

    // ---------------------------------------------------------------- pannelli

    Flickable {
        id: panels
        y: header.height
        visible: ribbon.expanded
        width: parent.width
        height: root.expandedHeight - y - 1
        contentWidth: panelRow.width
        contentHeight: height
        clip: true
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        Item {
            id: panelRow
            height: panels.height
            Repeater {
                id: panelRepeater
                model: ribbon.tabs.length > root.currentTab ? ribbon.tabs[root.currentTab].panels : []
                delegate: Panel {
                    required property var modelData
                    model: modelData
                }
                onCountChanged: root.scheduleFit()
            }
        }
        onWidthChanged: root.scheduleFit()
        // Rotella: scorre i pannelli quando non ci stanno.
        WheelHandler {
            orientation: Qt.Vertical
            property: "contentX"
            rotationScale: -3
        }
    }
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.border }
}
