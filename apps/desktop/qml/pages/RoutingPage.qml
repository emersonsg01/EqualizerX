import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EqualizerX

ScrollView {
    id: page

    required property var service
    required property var renderDevices
    required property var captureDevices

    // 0 = tone, 1 = capture (input), 2 = loopback (what an output plays),
    // 3 = all system audio, 4 = one program / window
    property int sourceKind: 3
    property string sourceDevice: ""
    property int sourceAppPid: 0

    function appLabel(a) {
        return (a.title ? a.title + "  —  " : "") + a.name + (a.playing ? qsTr("  ● tocando") : "")
    }
    property var checkedOutputs: ({})
    property int checkRevision: 0
    property string message: ""
    property bool messageIsError: false

    readonly property var sourceDevices: sourceKind === 1 ? captureDevices : renderDevices

    // Slider with ±5 ms nudge buttons, for fine timing adjustments.
    component FineSlider: RowLayout {
        id: fine
        property string label
        property real value
        property real to: 1000
        signal adjusted(real v)
        Layout.fillWidth: true
        spacing: 6
        Label { text: fine.label; color: Theme.textMuted; Layout.preferredWidth: 110 }
        ToolButton { text: "−5"; onClicked: fine.adjusted(fine.value - 5) }
        Slider {
            Layout.fillWidth: true
            from: 0; to: fine.to; stepSize: 1
            value: fine.value
            onMoved: fine.adjusted(value)
        }
        ToolButton { text: "+5"; onClicked: fine.adjusted(fine.value + 5) }
        Label {
            text: Math.round(fine.value) + " ms"
            color: Theme.text
            font.family: Theme.mono
            Layout.preferredWidth: 64
            horizontalAlignment: Text.AlignRight
        }
    }

    function isChecked(id) { checkRevision; return checkedOutputs[id] === true }
    function setChecked(id, on) { checkedOutputs[id] = on; checkRevision++ }
    function selectedOutputs() {
        return renderDevices.filter(d => isChecked(d.id) && !(sourceKind === 2 && d.id === sourceDevice)).map(d => d.id)
    }
    function sourceSpec() {
        if (sourceKind === 0) return "tone:" + toneHz.value
        if (sourceKind === 3) return "system"
        if (sourceKind === 5) return "player"
        if (sourceKind === 4) return "app:" + sourceAppPid
        return (sourceKind === 1 ? "capture:" : "loopback:") + sourceDevice
    }

    // The EqualizerX virtual device (driver), when installed: apps play into it and
    // it is the natural source for routing.
    readonly property var virtualDevice: renderDevices.find(d => /\((Tesseract Equalizer|EqualizerX)\)|^(Tesseract Equalizer|EqualizerX)$/.test(d.name))

    function pickSourceDevice() {
        if (sourceDevices.find(d => d.id === sourceDevice))
            return
        const def = (sourceKind === 2 && virtualDevice) || sourceDevices.find(d => d.default) || sourceDevices[0]
        sourceDevice = def ? def.id : ""
    }
    onSourceDevicesChanged: pickSourceDevice()
    onSourceKindChanged: {
        pickSourceDevice()
        if (sourceKind === 4) {
            service.refreshApps()
            if (sourceAppPid === 0) {
                const playing = service.apps.find(a => a.playing && a.title) || service.apps.find(a => a.playing)
                if (playing) sourceAppPid = playing.pid
            }
        }
    }

    Connections {
        target: page.service
        // Pre-select the outputs of the running route the first time we see it.
        function onRouteChanged() {
            if (page.checkRevision > 0 || !page.service.routeActive)
                return
            const outs = page.service.route.outputs || []
            outs.forEach(o => page.checkedOutputs[o.id] = true)
            page.checkRevision++
        }
        function onRouteCommandFinished(ok, text) {
            page.messageIsError = !ok
            page.message = ok ? "" : text
        }
    }

    contentWidth: availableWidth
    clip: true

    ColumnLayout {
        width: page.availableWidth
        spacing: Theme.gap

        Label {
            Layout.leftMargin: 28
            Layout.rightMargin: 28
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            text: qsTr("Toque uma fonte em várias saídas ao mesmo tempo — fones, caixas, monitor HDMI — cada uma com EQ e efeitos próprios. "
                     + "Taxas (44,1 / 48 / 96 kHz…), canais (mono, estéreo, 5.1, 7.1) e o relógio de cada aparelho são convertidos automaticamente.")
            color: Theme.textMuted
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 28
            Layout.rightMargin: 28
            spacing: Theme.gap

            Card {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignTop
                title: qsTr("1 · Fonte")
                subtitle: qsTr("De onde vem o áudio")

                Repeater {
                    model: [
                        { label: qsTr("Todo o som do sistema"),
                          hint: qsTr("Todos os programas (menos o próprio Tesseract Equalizer), em qualquer saída"), kind: 3 },
                        { label: qsTr("Um programa ou janela"),
                          hint: qsTr("Só o som de um app: navegador, Spotify, jogo, chamada…"), kind: 4 },
                        { label: qsTr("O que uma saída está tocando (loopback)"),
                          hint: page.virtualDevice ? qsTr("Escolha “Tesseract Equalizer” no som do Windows: tudo que tocar nele passa por aqui")
                                                   : qsTr("Ex.: a música do navegador no headset"), kind: 2 },
                        { label: qsTr("Entrada / microfone"), hint: qsTr("Microfone, linha ou placa de captura"), kind: 1 },
                        { label: qsTr("Tesseract Player"), hint: qsTr("As músicas e vídeos da fila do player"), kind: 5 },
                        { label: qsTr("Tom de teste"), hint: qsTr("Senoide a −12 dBFS para conferir as saídas"), kind: 0 }
                    ]
                    ColumnLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: -8
                        RadioButton {
                            Layout.fillWidth: true
                            text: modelData.label
                            checked: page.sourceKind === modelData.kind
                            onClicked: page.sourceKind = modelData.kind
                        }
                        Label {
                            text: modelData.hint
                            color: Theme.textMuted
                            font.pixelSize: 11
                            leftPadding: 48
                            bottomPadding: 6
                        }
                    }
                }

                RowLayout {
                    visible: page.sourceKind === 4
                    Layout.fillWidth: true
                    ComboBox {
                        id: appBox
                        Layout.fillWidth: true
                        model: page.service.apps
                        textRole: "name"
                        valueRole: "pid"
                        displayText: currentIndex >= 0 ? page.appLabel(page.service.apps[currentIndex]) : qsTr("Escolha um programa")
                        currentIndex: page.service.apps.findIndex(a => a.pid === page.sourceAppPid)
                        onActivated: page.sourceAppPid = currentValue
                        delegate: ItemDelegate {
                            required property var modelData
                            required property int index
                            width: appBox.width
                            text: page.appLabel(modelData)
                            highlighted: appBox.highlightedIndex === index
                        }
                    }
                    ToolButton {
                        text: "⟳"
                        onClicked: page.service.refreshApps()
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Atualizar a lista de programas e janelas")
                    }
                }
                Label {
                    visible: page.sourceKind === 3 || page.sourceKind === 4
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Theme.textDim
                    font.pixelSize: 11
                    text: qsTr("O som continua saindo também onde o programa toca. Para ouvir só pelo Tesseract Equalizer, "
                             + "mande o programa (ou o Windows) para uma saída que você não escuta.")
                }
                ComboBox {
                    visible: page.sourceKind === 1 || page.sourceKind === 2
                    Layout.fillWidth: true
                    model: page.sourceDevices
                    textRole: "name"
                    valueRole: "id"
                    currentIndex: page.sourceDevices.findIndex(d => d.id === page.sourceDevice)
                    onActivated: page.sourceDevice = currentValue
                }
                RowLayout {
                    visible: page.sourceKind === 0
                    Label { text: qsTr("Frequência"); color: Theme.textMuted }
                    SpinBox { id: toneHz; from: 20; to: 20000; value: 440; stepSize: 10; editable: true }
                    Label { text: "Hz"; color: Theme.textMuted }
                }
            }

            Card {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignTop
                title: qsTr("2 · Saídas")
                subtitle: qsTr("Marque todas onde o som deve sair")

                Repeater {
                    model: page.renderDevices
                    CheckBox {
                        required property var modelData
                        readonly property bool isSource: page.sourceKind === 2 && modelData.id === page.sourceDevice
                        Layout.fillWidth: true
                        text: modelData.name + (isSource ? qsTr("  (é a fonte)") : "")
                        enabled: !isSource
                        checked: page.isChecked(modelData.id) && !isSource
                        onToggled: page.setChecked(modelData.id, checked)
                    }
                }
                Label {
                    visible: page.sourceKind === 2
                    text: qsTr("A própria fonte não pode ser saída: isso criaria realimentação.")
                    color: Theme.textDim
                    font.pixelSize: 11
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
            }
        }

        Card {
            Layout.fillWidth: true
            Layout.leftMargin: 28
            Layout.rightMargin: 28
            Layout.bottomMargin: page.service.routeActive ? 0 : 28
            highlighted: page.service.routeActive

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        text: page.service.routeActive
                              ? qsTr("Rota ativa: ") + (page.service.route.sourceName || page.service.route.source)
                              : qsTr("Pronto para iniciar")
                        color: Theme.text
                        font.pixelSize: 15
                    }
                    Label {
                        text: page.message.length ? page.message
                              : (page.service.routeActive ? qsTr("Iniciar de novo substitui a rota atual.")
                                                          : page.selectedOutputs().length + qsTr(" saída(s) selecionada(s)"))
                        color: page.messageIsError ? Theme.danger : Theme.textMuted
                        wrapMode: Text.Wrap
                        Layout.fillWidth: true
                        font.pixelSize: 12
                    }
                }
                Button {
                    text: qsTr("Parar")
                    flat: true
                    visible: page.service.routeActive
                    onClicked: page.service.stopRoute()
                }
                Button {
                    text: page.service.routeActive ? qsTr("Aplicar") : qsTr("Iniciar rota")
                    highlighted: true
                    enabled: page.service.connected && page.selectedOutputs().length > 0
                             && (page.sourceKind === 0 || page.sourceKind === 3 || page.sourceKind === 5
                                 || (page.sourceKind === 4 && page.sourceAppPid > 0)
                                 || ((page.sourceKind === 1 || page.sourceKind === 2) && page.sourceDevice !== ""))
                    onClicked: page.service.startRoute(page.sourceSpec(), page.selectedOutputs())
                }
            }
        }

        // ------------------------------------------------- Visual alignment
        // One device at a time plays clicks; the animation flashes when the click
        // should be heard. Align every device's sound to the same flash and they are
        // aligned with each other (and with the picture on screen).
        Dialog {
            id: visualSync
            parent: Overlay.overlay
            anchors.centerIn: parent
            width: Math.min(880, parent ? parent.width - 60 : 880)
            height: Math.min(700, parent ? parent.height - 60 : 700)
            modal: true
            closePolicy: Popup.NoAutoClose
            title: qsTr("Alinhar o som com a animação")

            property string savedSource: ""
            property var savedOutputs: []
            property string deviceId: ""
            // When the flash happens after the click leaves the EqualizerX. Kept for
            // the whole session so every device is aligned to the same moment.
            property real animationOffsetMs: 400

            readonly property var current: (page.service.route.outputs || []).find(o => o.id === deviceId)
            readonly property bool clicking: (page.service.route.source || "").startsWith("click:")

            function begin(source, outputs) {
                savedSource = source
                savedOutputs = outputs.map(o => ({ id: o.id, name: o.name }))
                open()
                select(savedOutputs[0].id)
            }
            function select(id) {
                deviceId = id
                page.service.startRoute("click:60", [id]) // only this device plays
            }
            function setDelay(ms) {
                page.service.setParam(deviceId, "sync.delay", Math.max(0, Math.min(1000, Math.round(ms))))
            }
            function finish() {
                page.service.startRoute(savedSource, savedOutputs.map(o => o.id))
                close()
            }

            RowLayout {
                anchors.fill: parent
                spacing: 20

                // Device list
                ColumnLayout {
                    Layout.preferredWidth: 260
                    Layout.fillHeight: true
                    spacing: 6

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: Theme.textMuted
                        font.pixelSize: 12
                        text: qsTr("1. Escolha o aparelho mais lento (normalmente o Bluetooth), deixe o atraso dele em 0 e "
                                 + "mova “Animação” até o bipe coincidir com o pulso.\n"
                                 + "2. Depois, em cada outro aparelho, mova só “Este aparelho”.")
                    }
                    Repeater {
                        model: visualSync.savedOutputs
                        RadioButton {
                            required property var modelData
                            Layout.fillWidth: true
                            text: modelData.name
                            checked: visualSync.deviceId === modelData.id
                            onClicked: visualSync.select(modelData.id)
                            contentItem: Label {
                                text: parent.text
                                leftPadding: parent.indicator.width + 8
                                color: Theme.text
                                elide: Text.ElideRight
                                verticalAlignment: Text.AlignVCenter
                            }
                        }
                    }
                    Item { Layout.fillHeight: true }
                    RowLayout {
                        Layout.fillWidth: true
                        Button { text: qsTr("Concluir"); highlighted: true; onClicked: visualSync.finish() }
                    }
                }

                // Animation + controls
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 10

                    SyncPulse {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        service: page.service
                        startNs: visualSync.clicking ? (page.service.route.clickStartNs || "") : ""
                        intervalMs: 60000 / Math.max(page.service.route.clickBpm || 60, 1)
                        offsetMs: visualSync.animationOffsetMs
                    }

                    FineSlider {
                        label: qsTr("Animação")
                        to: 1500
                        value: visualSync.animationOffsetMs
                        onAdjusted: (v) => visualSync.animationOffsetMs = Math.max(0, Math.min(1500, v))
                    }
                    FineSlider {
                        label: qsTr("Este aparelho")
                        value: visualSync.current ? visualSync.current.syncDelayMs : 0
                        enabled: visualSync.current !== undefined
                        onAdjusted: (v) => visualSync.setDelay(v)
                    }
                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: Theme.textDim
                        font.pixelSize: 11
                        text: qsTr("Som antes do pulso → aumente “Este aparelho”. Som depois do pulso → diminua "
                                 + "(se já estiver em 0, este é o mais lento: aumente “Animação”).")
                    }
                }
            }
        }

        // ------------------------------------------------- Calibration wizard
        // Measures each output's real latency (Bluetooth, TV processing included)
        // with a microphone, then sets every sync.delay so all devices line up with
        // the slowest. The route is paused while measuring.
        Dialog {
            id: calibration
            parent: Overlay.overlay
            anchors.centerIn: parent
            width: Math.min(720, parent ? parent.width - 80 : 720)
            modal: true
            closePolicy: Popup.NoAutoClose
            title: qsTr("Calibrar sincronia com microfone")

            property string savedSource: ""
            property var savedOutputs: []
            property var results: ({})   // id -> { ms, error, busy }
            property int revision: 0
            property bool busy: false
            property string micId: ""

            readonly property var measured: {
                revision
                return savedOutputs.filter(o => results[o.id] && results[o.id].ms !== undefined)
            }

            function begin(source, outputs) {
                savedSource = source
                savedOutputs = outputs.map(o => ({ id: o.id, name: o.name }))
                results = ({})
                revision++
                const mics = page.captureDevices
                const preferred = mics.find(d => !/AM21|Headset \(/i.test(d.name) && d.default)
                                  || mics.find(d => !/AM21/i.test(d.name)) || mics[0]
                micId = preferred ? preferred.id : ""
                page.service.stopRoute() // the music would mask the probe
                open()
            }
            function setResult(id, value) {
                results[id] = value
                revision++
            }
            function measure(id) {
                busy = true
                setResult(id, { busy: true })
                page.service.command("MEASURE " + id + " " + micId, function(response) {
                    busy = false
                    const m = response.match(/latency_ms=(-?[\d.]+)/)
                    if (response.startsWith("OK") && m)
                        setResult(id, { ms: parseFloat(m[1]) })
                    else
                        setResult(id, { error: response.replace(/^ERROR /, "") })
                })
            }
            function finish(apply) {
                if (apply && measured.length > 1) {
                    const slowest = Math.max(...measured.map(o => results[o.id].ms))
                    measured.forEach(o => page.service.setParam(o.id, "sync.delay",
                                                                Math.round(slowest - results[o.id].ms)))
                }
                page.service.startRoute(savedSource, savedOutputs.map(o => o.id))
                close()
            }

            ColumnLayout {
                anchors.fill: parent
                spacing: 12

                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Theme.textMuted
                    text: qsTr("Para cada aparelho: aproxime-o do microfone e clique em Medir. Um fone deve ficar "
                             + "encostado no microfone; para TV e caixas, deixe o microfone onde você escuta. "
                             + "Use um volume médio. Cada medição leva ~3 s e toca um “piu” curto.")
                }
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: qsTr("Microfone"); color: Theme.textMuted }
                    ComboBox {
                        Layout.fillWidth: true
                        model: page.captureDevices
                        textRole: "name"
                        valueRole: "id"
                        enabled: !calibration.busy
                        currentIndex: page.captureDevices.findIndex(d => d.id === calibration.micId)
                        onActivated: calibration.micId = currentValue
                    }
                }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Theme.warn
                    font.pixelSize: 11
                    text: qsTr("Evite o microfone de um fone Bluetooth (ele muda o fone para o modo de chamada) "
                             + "e microfones com cancelamento de ruído forte.")
                }

                Repeater {
                    model: calibration.savedOutputs
                    RowLayout {
                        required property var modelData
                        readonly property var result: (calibration.revision, calibration.results[modelData.id])
                        Layout.fillWidth: true
                        spacing: 12
                        Label {
                            text: modelData.name
                            color: Theme.text
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Label {
                            Layout.preferredWidth: 260
                            horizontalAlignment: Text.AlignRight
                            elide: Text.ElideRight
                            text: !result ? "—"
                                  : result.busy ? qsTr("medindo…")
                                  : result.error ? result.error
                                  : Math.round(result.ms) + " ms"
                            color: result && result.error ? Theme.danger : (result && result.ms !== undefined ? Theme.cyan : Theme.textMuted)
                            font.family: result && result.ms !== undefined ? Theme.mono : ""
                            ToolTip.visible: result && result.error && hoverArea.containsMouse
                            ToolTip.text: result && result.error ? result.error : ""
                            MouseArea { id: hoverArea; anchors.fill: parent; hoverEnabled: true }
                        }
                        Button {
                            text: result && result.ms !== undefined ? qsTr("Medir de novo") : qsTr("Medir")
                            enabled: !calibration.busy && calibration.micId !== ""
                            onClicked: calibration.measure(modelData.id)
                        }
                    }
                }

                Label {
                    visible: calibration.measured.length > 1
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Theme.textMuted
                    font.pixelSize: 12
                    text: {
                        if (calibration.measured.length < 2) return ""
                        const r = calibration.results
                        const slowest = Math.max(...calibration.measured.map(o => r[o.id].ms))
                        return qsTr("Atrasos que serão aplicados: ") + calibration.measured
                            .map(o => o.name.replace(/\s*\(.*$/, "") + " +" + Math.round(slowest - r[o.id].ms) + " ms").join("  ·  ")
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }
                    Button {
                        text: qsTr("Cancelar")
                        flat: true
                        enabled: !calibration.busy
                        onClicked: calibration.finish(false)
                    }
                    Button {
                        text: qsTr("Aplicar e voltar à música")
                        highlighted: true
                        enabled: !calibration.busy && calibration.measured.length > 1
                        onClicked: calibration.finish(true)
                    }
                }
            }
        }

        // ------------------------------------------------------------ Sync
        Card {
            id: syncCard
            Layout.fillWidth: true
            Layout.leftMargin: 28
            Layout.rightMargin: 28
            Layout.bottomMargin: 28
            visible: page.service.routeActive
            title: qsTr("Sincronia entre aparelhos")
            subtitle: qsTr("Cada aparelho tem seu próprio atraso (Bluetooth ~150–250 ms, TVs 30–100 ms) e o Windows não informa esse valor. "
                         + "Atrase os aparelhos mais rápidos até soarem juntos com o mais lento. Use os cliques para comparar de ouvido.")

            readonly property var outputs: page.service.route.outputs || []
            readonly property string source: page.service.route.source || ""
            readonly property bool clicking: source.startsWith("click:")
            readonly property string sourceDeviceId: source.startsWith("loopback:") ? source.substring(9) : ""
            readonly property var sourceDevice: page.service.devices.find(d => d.id === sourceDeviceId || String(d.index) === sourceDeviceId)
            property string sourceBeforeClicks: ""

            headerItems: [
                Button {
                    text: qsTr("Alinhar com animação")
                    highlighted: true
                    enabled: syncCard.outputs.length > 0 && !syncCard.clicking
                    onClicked: visualSync.begin(syncCard.source, syncCard.outputs)
                },
                Button {
                    text: qsTr("Calibrar com microfone")
                    flat: true
                    enabled: syncCard.outputs.length > 1 && !syncCard.clicking
                    onClicked: calibration.begin(syncCard.source, syncCard.outputs)
                },
                Button {
                    text: syncCard.clicking ? qsTr("Voltar para a fonte") : qsTr("Tocar cliques")
                    flat: !syncCard.clicking
                    enabled: syncCard.outputs.length > 0 && (!syncCard.clicking || syncCard.sourceBeforeClicks.length > 0)
                    onClicked: {
                        const ids = syncCard.outputs.map(o => o.id)
                        if (syncCard.clicking) {
                            page.service.startRoute(syncCard.sourceBeforeClicks, ids)
                        } else {
                            syncCard.sourceBeforeClicks = syncCard.source
                            page.service.startRoute("click:60", ids)
                        }
                    }
                },
                Button {
                    text: qsTr("Zerar atrasos")
                    flat: true
                    onClicked: syncCard.outputs.forEach(o => page.service.setParam(o.id, "sync.delay", 0))
                }
            ]

            // The loopback source keeps playing directly through Windows: it cannot be
            // delayed, so it can only line up if it is the slowest device.
            Rectangle {
                visible: syncCard.sourceDevice !== undefined
                Layout.fillWidth: true
                implicitHeight: hint.implicitHeight + 20
                radius: 10
                color: Qt.rgba(0.98, 0.75, 0.14, 0.08)
                border.color: Qt.rgba(0.98, 0.75, 0.14, 0.35)
                Label {
                    id: hint
                    anchors.fill: parent
                    anchors.margins: 10
                    wrapMode: Text.Wrap
                    color: Theme.warn
                    font.pixelSize: 12
                    text: qsTr("“%1” toca o som original direto pelo Windows, fora do Tesseract Equalizer, e não pode ser atrasado. "
                             + "Para sincronizar todos os aparelhos que você ouve, toque a música numa saída que você NÃO escuta "
                             + "(por exemplo, Realtek Digital ou Sonic Studio), use-a como fonte e marque todos os aparelhos audíveis como saídas.")
                          .arg(syncCard.sourceDevice ? syncCard.sourceDevice.name : "")
                }
            }

            Repeater {
                model: syncCard.outputs
                RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 14

                    ColumnLayout {
                        Layout.preferredWidth: 300
                        spacing: 0
                        Label {
                            text: modelData.name
                            color: Theme.text
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        Label {
                            text: qsTr("Tesseract Equalizer ~%1 ms + o atraso do próprio aparelho").arg(Math.round(modelData.latencyMs))
                            color: Theme.textMuted
                            font.pixelSize: 11
                        }
                    }
                    Slider {
                        Layout.fillWidth: true
                        from: 0; to: 1000; stepSize: 5
                        value: modelData.syncDelayMs
                        onMoved: page.service.setParam(modelData.id, "sync.delay", value)
                    }
                    Label {
                        text: "+" + Math.round(modelData.syncDelayMs) + " ms"
                        color: modelData.syncDelayMs > 0 ? Theme.cyan : Theme.textMuted
                        font.family: Theme.mono
                        Layout.preferredWidth: 70
                        horizontalAlignment: Text.AlignRight
                    }
                }
            }
        }
    }
}
