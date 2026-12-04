import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EqualizerX

// VST3 plug-ins (spec section 8): two inserts per device. Each plug-in runs in
// its own process; if it crashes or hangs, the sound keeps going without it
// and it is restarted automatically.
ScrollView {
    id: page

    required property var service
    required property string device

    property var available: []      // scanned plug-ins
    property var scanErrors: []
    property bool scanning: false
    property var slots: []          // PLUGIN STATUS
    property string message: ""

    function parse(response) {
        if (!response.startsWith("OK "))
            return null
        try { return JSON.parse(response.substring(3)) } catch (e) { return null }
    }
    function refreshStatus() {
        if (!service.connected || device === "")
            return
        service.command("PLUGIN STATUS " + device + " JSON", (r) => {
            const j = parse(r)
            if (j) page.slots = j.slots
        })
    }
    function scan(force) {
        scanning = true
        service.command(force ? "PLUGINS SCAN JSON" : "PLUGINS JSON", (r) => {
            scanning = false
            const j = parse(r)
            if (j) { page.available = j.plugins; page.scanErrors = j.errors }
            else page.message = r
        })
    }
    function run(line) {
        message = ""
        service.command(line, (r) => {
            if (!r.startsWith("OK")) page.message = r.replace(/^ERROR /, "")
            refreshStatus()
        })
    }

    readonly property bool active: visible && service.connected
    onActiveChanged: if (active) { if (available.length === 0 && !scanning) scan(false); refreshStatus() }
    onDeviceChanged: refreshStatus()

    Timer {
        interval: 1000
        repeat: true
        running: page.visible && page.service.connected
        onTriggered: page.refreshStatus()
    }

    contentWidth: availableWidth
    clip: true

    ColumnLayout {
        width: page.availableWidth
        spacing: Theme.gap

        RowLayout {
            Layout.leftMargin: 28
            Layout.rightMargin: 28
            Layout.fillWidth: true
            spacing: 12
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.textMuted
                text: page.scanning ? qsTr("Procurando plugins VST3…")
                                    : qsTr("%1 efeito(s) VST3 encontrado(s) nas pastas padrão. Cada plugin roda isolado: se travar ou fechar, o áudio continua e ele é reiniciado.").arg(page.available.length)
            }
            BusyIndicator { running: page.scanning; visible: running; implicitWidth: 32; implicitHeight: 32 }
            Button {
                text: qsTr("Procurar novamente")
                enabled: !page.scanning
                onClicked: page.scan(true)
            }
        }

        Label {
            visible: page.message.length > 0
            Layout.leftMargin: 28
            Layout.rightMargin: 28
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.danger
            text: page.message
        }

        GridLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 28
            Layout.rightMargin: 28
            columns: 2
            columnSpacing: Theme.gap
            rowSpacing: Theme.gap

            Repeater {
                model: page.slots
                delegate: Card {
                    id: slotCard
                    required property var modelData
                    required property int index
                    readonly property var s: modelData
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.alignment: Qt.AlignTop
                    title: qsTr("Slot %1").arg(index + 1) + (s.loaded ? " — " + s.name : "")
                    subtitle: !s.loaded ? qsTr("Vazio")
                              : (s.vendor + (s.running ? qsTr(" · ativo") : qsTr(" · parado"))
                                 + (s.latency > 0 ? qsTr(" · latência %1 amostras").arg(s.latency) : ""))
                    highlighted: s.loaded && s.running && s.enabled
                    headerItems: [
                        Switch {
                            visible: slotCard.s.loaded
                            checked: slotCard.s.enabled
                            onToggled: page.run("SET " + page.device + " " + slotCard.s.slot + ".enabled " + (checked ? 1 : 0))
                        }
                    ]

                    ComboBox {
                        id: picker
                        Layout.fillWidth: true
                        model: page.available
                        textRole: "name"
                        displayText: currentIndex < 0 ? qsTr("Escolha um plugin…") : currentText
                        currentIndex: -1
                        delegate: ItemDelegate {
                            required property var modelData
                            required property int index
                            width: ListView.view.width
                            contentItem: Column {
                                Label { text: modelData.name; color: Theme.text }
                                Label { text: modelData.vendor + " · " + modelData.category; color: Theme.textMuted; font.pixelSize: 11 }
                            }
                            onClicked: picker.currentIndex = index
                        }
                    }
                    RowLayout {
                        spacing: 8
                        Button {
                            text: slotCard.s.loaded ? qsTr("Trocar") : qsTr("Carregar")
                            enabled: picker.currentIndex >= 0
                            highlighted: true
                            onClicked: {
                                const p = page.available[picker.currentIndex]
                                page.run("PLUGIN LOAD " + page.device + " " + slotCard.s.slot + " " + (p.cid || "-") + " " + p.path)
                            }
                        }
                        Button {
                            text: qsTr("Abrir editor")
                            enabled: slotCard.s.loaded && slotCard.s.running
                            onClicked: { page.service.allowForeground(); page.run("PLUGIN EDITOR " + page.device + " " + slotCard.s.slot) }
                        }
                        Button {
                            text: qsTr("Remover")
                            flat: true
                            enabled: slotCard.s.loaded
                            onClicked: page.run("PLUGIN UNLOAD " + page.device + " " + slotCard.s.slot)
                        }
                    }
                    ParamSlider {
                        visible: slotCard.s.loaded
                        service: page.service; device: page.device; path: slotCard.s.slot + ".mix"
                        label: qsTr("Mistura (seco ↔ processado)"); from: 0; to: 1; scale: 100; unit: "%"; decimals: 0
                    }
                    Label {
                        visible: slotCard.s.loaded && (slotCard.s.timeouts > 0 || slotCard.s.crashes > 0 || slotCard.s.error.length > 0)
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        font.pixelSize: 12
                        color: slotCard.s.running ? Theme.warn : Theme.danger
                        text: [slotCard.s.error,
                               slotCard.s.timeouts > 0 ? qsTr("%1 bloco(s) passaram sem o plugin (atrasou)").arg(slotCard.s.timeouts) : "",
                               slotCard.s.crashes > 0 ? qsTr("%1 falha(s)").arg(slotCard.s.crashes) : ""].filter(t => t).join(" · ")
                    }
                }
            }
        }

        Card {
            visible: page.scanErrors.length > 0
            Layout.fillWidth: true
            Layout.leftMargin: 28
            Layout.rightMargin: 28
            Layout.bottomMargin: 28
            title: qsTr("Plugins que não abriram")
            subtitle: qsTr("Foram testados isolados; nada afetou o áudio.")
            Repeater {
                model: page.scanErrors
                delegate: Label {
                    required property string modelData
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Theme.textMuted
                    font.pixelSize: 12
                    text: modelData
                }
            }
        }
    }
}
