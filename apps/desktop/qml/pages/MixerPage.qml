import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EqualizerX

// Mixer: master volume for everything, one strip per output with its volume and
// a fader + mute per channel, all with live meters.
Item {
    id: page

    required property var service

    readonly property var route: service.route
    readonly property var outputs: route.outputs || []
    readonly property real masterDb: route.masterGainDb !== undefined ? route.masterGainDb : 0
    readonly property bool masterMuted: route.masterMute === true

    function channelName(count, index) {
        const names = {
            1: ["M"], 2: ["L", "R"], 3: ["L", "R", "C"], 4: ["L", "R", "BL", "BR"],
            6: ["L", "R", "C", "LFE", "BL", "BR"], 8: ["L", "R", "C", "LFE", "BL", "BR", "SL", "SR"]
        }
        return names[count] ? names[count][index] : String(index + 1)
    }
    function dbText(db) { return db <= -59.5 ? "-∞" : (db > 0 ? "+" : "") + db.toFixed(1) }
    function maxPeak(list) {
        let m = -120
        for (let i = 0; i < (list ? list.length : 0); ++i) m = Math.max(m, list[i])
        return m
    }

    // Vertical fader with value label and mute button.
    component Fader: ColumnLayout {
        id: fader
        property string label
        property real value: 0
        property bool muted: false
        property real meterDb: -120
        property bool big: false
        property color accent: Theme.cyan
        signal moved(real v)
        signal muteToggled()

        spacing: 6
        Layout.fillHeight: true

        Label {
            Layout.alignment: Qt.AlignHCenter
            text: fader.muted ? qsTr("mudo") : page.dbText(fader.value)
            color: fader.muted ? Theme.danger : Theme.text
            font.family: Theme.mono
            font.pixelSize: fader.big ? 13 : 11
        }
        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.fillHeight: true
            spacing: 4
            Slider {
                Layout.fillHeight: true
                Layout.preferredWidth: fader.big ? 44 : 30
                orientation: Qt.Vertical
                from: -60; to: 12; stepSize: 0.5
                value: fader.value
                opacity: fader.muted ? 0.45 : 1
                onMoved: fader.moved(value)
                // double-click resets to 0 dB
                TapHandler { onDoubleTapped: fader.moved(0) }
            }
            LevelMeter {
                Layout.fillHeight: true
                Layout.preferredWidth: fader.big ? 10 : 6
                vertical: true
                db: fader.meterDb
            }
        }
        Button {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: fader.big ? 64 : 40
            Layout.preferredHeight: 30
            text: "M"
            checkable: true
            checked: fader.muted
            onClicked: fader.muteToggled()
            palette.button: fader.muted ? Theme.danger : Theme.panelAlt
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Mudo")
        }
        Label {
            Layout.alignment: Qt.AlignHCenter
            text: fader.label
            color: fader.big ? fader.accent : Theme.textMuted
            font.pixelSize: fader.big ? 13 : 11
            font.weight: fader.big ? Font.DemiBold : Font.Normal
            font.letterSpacing: fader.big ? 1.5 : 0
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 28
        anchors.rightMargin: 28
        anchors.bottomMargin: 28
        spacing: Theme.gap

        // ------------------------------------------------------- Master
        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 150
            radius: Theme.radius
            color: Theme.panel
            border.color: page.masterMuted ? Theme.danger : Theme.violet

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 8
                Label {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Todas as saídas")
                    color: Theme.textMuted
                    font.pixelSize: 11
                }
                Fader {
                    Layout.alignment: Qt.AlignHCenter
                    big: true
                    accent: Theme.violet
                    label: "MASTER"
                    value: page.masterDb
                    muted: page.masterMuted
                    meterDb: page.outputs.reduce((m, o) => Math.max(m, page.maxPeak(o.peakDb)), -120)
                    onMoved: (v) => page.service.setParam("master", "gain", v)
                    onMuteToggled: page.service.setParam("master", "mute", page.masterMuted ? 0 : 1)
                }
            }
        }

        // ------------------------------------------------------- Output strips
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Label {
                anchors.centerIn: parent
                visible: page.outputs.length === 0
                width: parent.width * 0.7
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: Theme.textMuted
                text: qsTr("Inicie uma rota em Roteamento: cada saída aparece aqui com o volume dela e de cada canal. "
                         + "O master já pode ser ajustado.")
            }

            ScrollView {
                anchors.fill: parent
                visible: page.outputs.length > 0
                contentHeight: availableHeight
                clip: true

                Row {
                    height: parent.height
                    spacing: Theme.gap

                    Repeater {
                        model: page.outputs

                        Rectangle {
                            id: strip
                            required property var modelData
                            readonly property var gains: modelData.channelGainDb || []
                            readonly property var mutes: modelData.channelMute || []

                            height: parent.height
                            width: Math.max(220, 110 + gains.length * 52)
                            radius: Theme.radius
                            color: Theme.panel
                            border.color: modelData.mute ? Theme.danger
                                          : (page.maxPeak(modelData.peakDb) > -60 ? Theme.cyan : Theme.border)

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 14
                                spacing: 6

                                Label {
                                    Layout.fillWidth: true
                                    text: strip.modelData.name
                                    color: Theme.text
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                }
                                Label {
                                    text: (strip.modelData.sampleRate / 1000).toFixed(1) + " kHz · "
                                          + strip.gains.length + qsTr(" canais")
                                          + (strip.modelData.running ? "" : qsTr(" · desconectado"))
                                    color: strip.modelData.running ? Theme.textMuted : Theme.danger
                                    font.pixelSize: 11
                                }

                                RowLayout {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    spacing: 6

                                    // per-channel faders
                                    Repeater {
                                        model: strip.gains.length
                                        Fader {
                                            required property int index
                                            label: page.channelName(strip.gains.length, index)
                                            value: strip.gains[index]
                                            muted: strip.mutes[index] === true
                                            meterDb: strip.modelData.peakDb[index] !== undefined ? strip.modelData.peakDb[index] : -120
                                            onMoved: (v) => page.service.setParam(strip.modelData.id, "channels.ch" + (index + 1) + ".gain", v)
                                            onMuteToggled: page.service.setParam(strip.modelData.id, "channels.ch" + (index + 1) + ".mute",
                                                                                 strip.mutes[index] ? 0 : 1)
                                        }
                                    }

                                    Rectangle { Layout.fillHeight: true; Layout.preferredWidth: 1; color: Theme.border }

                                    // device volume
                                    Fader {
                                        big: true
                                        label: qsTr("SAÍDA")
                                        value: strip.modelData.gainDb
                                        muted: strip.modelData.mute
                                        meterDb: page.maxPeak(strip.modelData.peakDb)
                                        onMoved: (v) => page.service.setParam(strip.modelData.id, "output.gain", v)
                                        onMuteToggled: page.service.setParam(strip.modelData.id, "output.mute",
                                                                             strip.modelData.mute ? 0 : 1)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
