// «Настройки» → VPN (docs/VPN.md): включить, «российское — напрямую», серверы подписок и свои с пингом, выбрать,
// добавить ссылку или подписку (вставкой из буфера), обновить, удалить. Данные и действия — naomid
// (naomiPhone.vpn, org.naomi.Phone.Vpn). Сами ссылки и ключи сюда не приходят: только имена, хосты, пинг.
// Касание сервера — выбрать; долгое нажатие на сервер или подписку — удалить. Ввод — в листе снизу, над клавиатурой.
import QtQuick
import Naomi.Ui

Item {
    id: root
    property bool active
    property bool inUse
    property real keyboardHeight: 0
    signal backRequested()

    readonly property var vpn: naomiPhone.vpn
    property string sheetMode: ""      // "" — нет; add — ссылка или подписка; remove — удалить
    property string sheetId: ""
    property string sheetName: ""
    property string note: ""

    function back() {
        if (sheetMode === "")
            return false
        closeSheet()
        return true
    }
    function openSheet(mode, id, name) {
        sheetMode = mode
        sheetId = id || ""
        sheetName = name || ""
        if (mode === "add") {
            input.text = ""
            input.forceActiveFocus()
            Qt.inputMethod.show()
        }
    }
    function closeSheet() {
        sheetMode = ""
        Qt.inputMethod.hide()
        root.forceActiveFocus()
    }
    function add() {
        const text = input.text.trim()
        if (text === "")
            return
        note = "добавляю…"
        vpn.call("Import", [text], n => root.note = n > 0 ? "добавлено серверов: " + n : "новых серверов нет")
        closeSheet()
    }
    function pingText(ms) { return ms > 0 ? ms + " мс" : ms < 0 ? "нет ответа" : "" }
    function size(bytes) {
        return bytes >= 1073741824 ? (bytes / 1073741824).toFixed(1) + " ГБ" : Math.round(bytes / 1048576) + " МБ"
    }
    function groupLine(g) {
        const parts = []
        if (g.total > 0)
            parts.push(size(g.used) + " из " + size(g.total))
        if (g.expire > 0)
            parts.push("до " + new Date(g.expire * 1000).toLocaleDateString(Qt.locale("ru_RU"), "d MMM yyyy"))
        if (g.skipped > 0)
            parts.push("пропущено " + g.skipped)
        return parts.join(" · ")
    }
    // серверы по группам: подписки по порядку, потом свои
    readonly property var sections: {
        const out = []
        for (const g of vpn.groups)
            out.push({ group: g, servers: vpn.servers.filter(s => s.group === g.id) })
        const own = vpn.servers.filter(s => s.group === "")
        if (own.length > 0)
            out.push({ group: null, servers: own })
        return out
    }

    Timer {   // пинг — раз в минуту, пока страницу смотрят
        interval: 60000
        repeat: true
        triggeredOnStart: true
        running: root.active && naomiPower.displayOn && root.vpn.servers.length > 0
        onTriggered: root.vpn.call("Ping")
    }
    onActiveChanged: if (!active && sheetMode !== "") closeSheet()

    Rectangle { anchors.fill: parent; color: Theme.canvas }

    Flickable {
        anchors.fill: parent
        anchors.topMargin: Theme.statusBarHeight
        contentHeight: content.height + 80 + (sheet.visible ? sheet.height + root.keyboardHeight : 0)
        boundsBehavior: Flickable.DragOverBounds
        Column {
            id: content
            x: Theme.margin
            y: 34
            width: root.width - 2 * Theme.margin
            spacing: 16
            Caps {
                text: "‹ настройки"
                font.pixelSize: 10
                TapHandler { margin: 12; onTapped: root.backRequested() }
            }
            Caps { text: "vpn"; color: Theme.amber; font.pixelSize: 12 }
            NToggle {
                width: parent.width
                label: "vpn"
                value: Theme.vpnLabel(root.vpn)
                on: root.vpn.enabled
                onClicked: root.vpn.call("SetEnabled", [!root.vpn.enabled])
            }
            Caps {
                visible: root.vpn.error !== ""
                width: parent.width
                wrapMode: Text.Wrap
                text: root.vpn.error
                color: Theme.bad
                font.pixelSize: 10
            }
            NToggle {
                width: parent.width
                label: "российское — напрямую"
                value: root.vpn.ruDirect ? "вкл" : "выкл"
                on: root.vpn.ruDirect
                onClicked: root.vpn.call("SetRuDirect", [!root.vpn.ruDirect])
            }
            Row {
                spacing: 8
                NButton { text: "добавить"; accent: true; onClicked: root.openSheet("add") }
                NButton { text: "обновить"; visible: root.vpn.groups.length > 0; onClicked: root.vpn.call("Refresh", [""]) }
                NButton { text: "пинг"; visible: root.vpn.servers.length > 0; onClicked: root.vpn.call("Ping") }
            }
            Caps { visible: root.note !== ""; text: root.note; font.pixelSize: 10 }
            Caps {
                visible: root.vpn.servers.length === 0 && root.vpn.groups.length === 0
                width: parent.width
                wrapMode: Text.Wrap
                text: "серверов нет — «добавить»: ссылка vless:// или адрес подписки"
                font.pixelSize: 10
            }
            Repeater {
                model: root.inUse ? root.sections : []
                delegate: Column {
                    id: sec
                    required property var modelData
                    width: content.width
                    spacing: 0
                    Item {
                        width: parent.width
                        height: head.height + 8
                        Column {
                            id: head
                            width: parent.width
                            Caps {
                                width: parent.width
                                elide: Text.ElideRight
                                text: sec.modelData.group ? sec.modelData.group.title : "свои"
                                color: Theme.amber
                                font.pixelSize: 10
                            }
                            Caps {
                                visible: !!sec.modelData.group && root.groupLine(sec.modelData.group) !== ""
                                text: sec.modelData.group ? root.groupLine(sec.modelData.group) : ""
                                font.pixelSize: 9
                            }
                            Caps {
                                visible: !!sec.modelData.group && sec.modelData.group.error !== ""
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: sec.modelData.group ? sec.modelData.group.error : ""
                                color: Theme.bad
                                font.pixelSize: 9
                            }
                        }
                        TapHandler {
                            enabled: !!sec.modelData.group
                            onLongPressed: root.openSheet("remove", sec.modelData.group.id, sec.modelData.group.title)
                        }
                    }
                    Repeater {
                        model: sec.modelData.servers
                        delegate: Item {
                            id: row
                            required property var modelData
                            readonly property bool current: modelData.id === root.vpn.server
                            width: sec.width
                            height: 54
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - status.width - 12
                                elide: Text.ElideRight
                                text: row.modelData.name
                                font.family: Theme.sans
                                font.pixelSize: 16
                                color: row.current ? Theme.amber : Theme.text
                            }
                            Caps {
                                id: status
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                font.pixelSize: 9
                                text: (row.current && root.vpn.state === "on" ? "подключено · " : "")
                                      + root.pingText(row.modelData.ping)
                                color: row.current ? Theme.amber : row.modelData.ping < 0 ? Theme.bad : Theme.dim
                            }
                            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.surfaceHigh }
                            TapHandler {
                                onTapped: root.vpn.call("Select", [row.modelData.id])
                                onLongPressed: root.openSheet("remove", row.modelData.id, row.modelData.name)
                            }
                        }
                    }
                }
            }
        }
    }

    // лист снизу: добавить (поле + «вставить» из буфера) или удалить
    Rectangle {
        id: sheet
        readonly property real pad: root.keyboardHeight > 0 ? 18 : 40
        visible: root.sheetMode !== ""
        width: parent.width
        height: sheetBody.height + 20 + pad + 20
        y: parent.height - root.keyboardHeight - height + 20
        color: Theme.canvas
        radius: 18
        border.width: 1
        border.color: Theme.amberEdge
        MouseArea { anchors.fill: parent }

        Column {
            id: sheetBody
            x: Theme.margin
            y: 20
            width: parent.width - 2 * Theme.margin
            spacing: 14
            Caps {
                width: parent.width
                elide: Text.ElideRight
                text: root.sheetMode === "add" ? "ссылка vless:// или адрес подписки" : "удалить · " + root.sheetName
                color: Theme.amber
                font.pixelSize: 10
            }
            Rectangle {
                visible: root.sheetMode === "add"
                width: parent.width
                height: 96
                radius: 3
                color: Theme.canvas
                border.width: 1
                border.color: input.activeFocus ? Theme.amberEdge : Theme.surfaceHigh
                clip: true
                TextEdit {
                    id: input
                    anchors.fill: parent
                    anchors.margins: 12
                    wrapMode: TextEdit.WrapAnywhere
                    font.family: Theme.sans
                    font.pixelSize: 14
                    color: Theme.text
                    selectionColor: Theme.amberEdge
                    inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData
                                      | Qt.ImhUrlCharactersOnly
                }
            }
            Row {
                spacing: 8
                NButton { text: "отмена"; onClicked: root.closeSheet() }
                NButton { visible: root.sheetMode === "add"; text: "вставить"; onClicked: input.paste() }
                NButton {
                    visible: root.sheetMode === "add"
                    text: "добавить"
                    accent: true
                    enabled: input.text.trim() !== ""
                    onClicked: root.add()
                }
                NButton {
                    visible: root.sheetMode === "remove"
                    text: "удалить"
                    accent: true
                    onClicked: { root.vpn.call("Remove", [root.sheetId]); root.closeSheet() }
                }
            }
        }
    }
}
