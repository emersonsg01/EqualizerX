import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EqualizerX

ScrollView {
    id: page

    required property var service
    required property string device

    property int selectedBand: 8
    readonly property var params: service.params
    readonly property var filterTypes: [
        qsTr("Pico (peaking)"), qsTr("Prateleira grave"), qsTr("Prateleira aguda"), qsTr("Passa-baixa"),
        qsTr("Passa-alta"), qsTr("Passa-faixa"), qsTr("Notch"), qsTr("All-pass")
    ]
    readonly property var presets: [
        { name: qsTr("Plano"),        gains: [0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0] },
        { name: qsTr("Graves"),       gains: [7,6.5,6,5,4,2.5,1,0,0,0,0,0,0,0,0,0] },
        { name: qsTr("Agudos"),       gains: [0,0,0,0,0,0,0,0,0,1,2,3,4,5,5.5,6] },
        { name: qsTr("V (balada)"),   gains: [6,5.5,4.5,3,1.5,0,-1.5,-2.5,-2.5,-1.5,0,1.5,3,4.5,5.5,6] },
        { name: qsTr("Voz"),          gains: [-3,-3,-2,-1,0,1,2.5,4,4.5,4,3,1.5,0,-1,-2,-3] },
        { name: qsTr("Rock"),         gains: [5,4.5,3.5,2,0,-1,-1.5,-1,0,1,2,3,3.5,4,4,4] },
        { name: qsTr("Eletrônica"),   gains: [6,6,5,3,1,0,0,-1,-1,0,1,2,3,4,4.5,5] },
        { name: qsTr("Cinema"),       gains: [5,4.5,4,2.5,1,0,0,1,2,2.5,2,1,1,2,2.5,3] }
    ]

    function get(path, def) {
        var v = params[path.replace(/\./g, "_")]
        return v !== undefined ? v : def
    }
    function set(path, value) { service.setParam(device, path, value) }
    function band(n, field) { return "eq.band" + (n + 1) + "." + field }

    function applyPreset(index) {
        var g = presets[index].gains
        for (var i = 0; i < 16; ++i)
            set(band(i, "gain"), g[i])
    }
    function resetAll() {
        set("eq.preamp", 0)
        for (var i = 0; i < 16; ++i) {
            set(band(i, "gain"), 0)
            set(band(i, "type"), 0)
            set(band(i, "q"), 1.41)
            set(band(i, "enabled"), 1)
            set(band(i, "frequency"), 25 * Math.pow(18000 / 25, i / 15))
        }
    }

    contentWidth: availableWidth
    clip: true

    ColumnLayout {
        width: page.availableWidth
        spacing: Theme.gap

        Card {
            Layout.fillWidth: true
            Layout.leftMargin: 28
            Layout.rightMargin: 28
            title: qsTr("Resposta de frequência")
            subtitle: qsTr("Equalizador de 16 bandas · gráfico ou paramétrico")

            headerItems: [
                ComboBox {
                    id: presetBox
                    Layout.preferredWidth: 170
                    model: page.presets.map(p => p.name)
                    displayText: qsTr("Preset: ") + currentText
                    onActivated: page.applyPreset(currentIndex)
                },
                Button { text: qsTr("Zerar"); flat: true; onClicked: { page.resetAll(); presetBox.currentIndex = 0 } },
                Switch {
                    text: qsTr("Ativo")
                    checked: page.get("eq.enabled", 1) >= 0.5
                    onToggled: page.set("eq.enabled", checked ? 1 : 0)
                }
            ]

            EqCurve {
                Layout.fillWidth: true
                Layout.preferredHeight: 240
                service: page.service
                selectedBand: page.selectedBand
            }
        }

        Card {
            Layout.fillWidth: true
            Layout.leftMargin: 28
            Layout.rightMargin: 28

            RowLayout {
                Layout.fillWidth: true
                spacing: 0

                // Preamp
                ColumnLayout {
                    Layout.preferredWidth: 64
                    spacing: 6
                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: (page.get("eq.preamp", 0) > 0 ? "+" : "") + page.get("eq.preamp", 0).toFixed(1)
                        color: Theme.violet
                        font.family: Theme.mono
                        font.pixelSize: 11
                    }
                    Slider {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.preferredHeight: 220
                        orientation: Qt.Vertical
                        from: -24; to: 24; stepSize: 0.5
                        value: page.get("eq.preamp", 0)
                        onMoved: page.set("eq.preamp", value)
                    }
                    Label {
                        Layout.alignment: Qt.AlignHCenter
                        text: "PRE"
                        color: Theme.violet
                        font.pixelSize: 11
                        font.letterSpacing: 1
                    }
                }

                Rectangle { Layout.preferredWidth: 1; Layout.fillHeight: true; color: Theme.border; Layout.margins: 6 }

                Repeater {
                    model: 16
                    ColumnLayout {
                        id: bandColumn
                        required property int index
                        readonly property bool selected: page.selectedBand === index
                        readonly property bool on: page.get(page.band(index, "enabled"), 1) >= 0.5
                        Layout.fillWidth: true
                        spacing: 6
                        opacity: on ? 1 : 0.4

                        Label {
                            Layout.alignment: Qt.AlignHCenter
                            readonly property real g: page.get(page.band(bandColumn.index, "gain"), 0)
                            text: (g > 0 ? "+" : "") + g.toFixed(1)
                            color: bandColumn.selected ? Theme.text : (g === 0 ? Theme.textDim : Theme.cyan)
                            font.family: Theme.mono
                            font.pixelSize: 11
                        }
                        Slider {
                            Layout.alignment: Qt.AlignHCenter
                            Layout.preferredHeight: 220
                            orientation: Qt.Vertical
                            from: -24; to: 24; stepSize: 0.5
                            value: page.get(page.band(bandColumn.index, "gain"), 0)
                            onPressedChanged: if (pressed) page.selectedBand = bandColumn.index
                            onMoved: page.set(page.band(bandColumn.index, "gain"), value)
                        }
                        Rectangle {
                            Layout.alignment: Qt.AlignHCenter
                            implicitWidth: freqLabel.implicitWidth + 10
                            implicitHeight: 20
                            radius: 6
                            color: bandColumn.selected ? Qt.rgba(0.13, 0.83, 0.93, 0.15) : "transparent"
                            border.color: bandColumn.selected ? Theme.cyan : "transparent"
                            Label {
                                id: freqLabel
                                anchors.centerIn: parent
                                text: Theme.formatHz(page.get(page.band(bandColumn.index, "frequency"), 1000))
                                color: bandColumn.selected ? Theme.cyan : Theme.textMuted
                                font.pixelSize: 11
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: page.selectedBand = bandColumn.index
                            }
                        }
                    }
                }
            }
        }

        Card {
            Layout.fillWidth: true
            Layout.leftMargin: 28
            Layout.rightMargin: 28
            Layout.bottomMargin: 28
            title: qsTr("Banda ") + (page.selectedBand + 1)
            subtitle: qsTr("Ajuste paramétrico da banda selecionada")

            headerItems: [
                Switch {
                    text: qsTr("Ligada")
                    checked: page.get(page.band(page.selectedBand, "enabled"), 1) >= 0.5
                    onToggled: page.set(page.band(page.selectedBand, "enabled"), checked ? 1 : 0)
                }
            ]

            GridLayout {
                Layout.fillWidth: true
                columns: 4
                columnSpacing: 24

                ColumnLayout {
                    Layout.preferredWidth: 1
                    Layout.fillWidth: true
                    Label { text: qsTr("Tipo de filtro"); color: Theme.textMuted; font.pixelSize: 12 }
                    ComboBox {
                        Layout.fillWidth: true
                        model: page.filterTypes
                        currentIndex: Math.round(page.get(page.band(page.selectedBand, "type"), 0))
                        onActivated: page.set(page.band(page.selectedBand, "type"), currentIndex)
                    }
                }
                ColumnLayout {
                    Layout.preferredWidth: 1
                    Layout.fillWidth: true
                    readonly property real hz: page.get(page.band(page.selectedBand, "frequency"), 1000)
                    RowLayout {
                        Label { text: qsTr("Frequência"); color: Theme.textMuted; font.pixelSize: 12; Layout.fillWidth: true }
                        Label { text: Math.round(parent.parent.hz) + " Hz"; color: Theme.text; font.family: Theme.mono; font.pixelSize: 12 }
                    }
                    Slider {
                        Layout.fillWidth: true
                        from: 0; to: 1
                        // logarithmic 20 Hz .. 20 kHz
                        value: Math.log(parent.hz / 20) / Math.log(1000)
                        onMoved: page.set(page.band(page.selectedBand, "frequency"), 20 * Math.pow(1000, value))
                    }
                }
                ColumnLayout {
                    Layout.preferredWidth: 1
                    Layout.fillWidth: true
                    readonly property real q: page.get(page.band(page.selectedBand, "q"), 1.41)
                    RowLayout {
                        Label { text: qsTr("Q (largura)"); color: Theme.textMuted; font.pixelSize: 12; Layout.fillWidth: true }
                        Label { text: parent.parent.q.toFixed(2); color: Theme.text; font.family: Theme.mono; font.pixelSize: 12 }
                    }
                    Slider {
                        Layout.fillWidth: true
                        from: 0; to: 1
                        // logarithmic 0.1 .. 10
                        value: Math.log(parent.q / 0.1) / Math.log(100)
                        onMoved: page.set(page.band(page.selectedBand, "q"), 0.1 * Math.pow(100, value))
                    }
                }
                ColumnLayout {
                    Layout.preferredWidth: 1
                    Layout.fillWidth: true
                    readonly property real g: page.get(page.band(page.selectedBand, "gain"), 0)
                    RowLayout {
                        Label { text: qsTr("Ganho"); color: Theme.textMuted; font.pixelSize: 12; Layout.fillWidth: true }
                        Label { text: Theme.formatDb(parent.parent.g); color: Theme.text; font.family: Theme.mono; font.pixelSize: 12 }
                    }
                    Slider {
                        Layout.fillWidth: true
                        from: -24; to: 24; stepSize: 0.5
                        value: parent.g
                        onMoved: page.set(page.band(page.selectedBand, "gain"), value)
                    }
                }
            }
        }
    }
}
