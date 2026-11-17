import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EqualizerX

ScrollView {
    id: page

    required property var service
    required property var renderDevices
    required property var captureDevices

    // 0 = tone, 1 = capture (input), 2 = loopback (what an output plays)
    property int sourceKind: 2
    property string sourceDevice: ""
    property var checkedOutputs: ({})
    property int checkRevision: 0
    property string message: ""
    property bool messageIsError: false

    readonly property var sourceDevices: sourceKind === 1 ? captureDevices : renderDevices

    function isChecked(id) { checkRevision; return checkedOutputs[id] === true }
    function setChecked(id, on) { checkedOutputs[id] = on; checkRevision++ }
    function selectedOutputs() {
        return renderDevices.filter(d => isChecked(d.id) && !(sourceKind === 2 && d.id === sourceDevice)).map(d => d.id)
    }
    function sourceSpec() {
        if (sourceKind === 0) return "tone:" + toneHz.value
        return (sourceKind === 1 ? "capture:" : "loopback:") + sourceDevice
    }

    function pickSourceDevice() {
        if (sourceDevices.find(d => d.id === sourceDevice))
            return
        const def = sourceDevices.find(d => d.default) || sourceDevices[0]
        sourceDevice = def ? def.id : ""
    }
    onSourceDevicesChanged: pickSourceDevice()
    onSourceKindChanged: pickSourceDevice()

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
            text: qsTr("Toque uma fonte em várias saídas ao mesmo tempo — fones, caixas, monitor HDMI — cada uma com EQ e efeitos próprios.")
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
                        { label: qsTr("O que uma saída está tocando (loopback)"), hint: qsTr("Ex.: a música do navegador no headset"), kind: 2 },
                        { label: qsTr("Entrada / microfone"), hint: qsTr("Microfone, linha ou placa de captura"), kind: 1 },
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

                ComboBox {
                    visible: page.sourceKind !== 0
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
            Layout.bottomMargin: 28
            highlighted: page.service.routeActive

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Label {
                        text: page.service.routeActive ? qsTr("Rota ativa: ") + page.service.route.source : qsTr("Pronto para iniciar")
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
                             && (page.sourceKind === 0 || page.sourceDevice !== "")
                    onClicked: page.service.startRoute(page.sourceSpec(), page.selectedOutputs())
                }
            }
        }
    }
}
