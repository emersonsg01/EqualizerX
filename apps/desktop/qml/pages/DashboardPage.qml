import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EqualizerX

ScrollView {
    id: page

    required property var service
    signal openPage(int index)

    readonly property var route: service.route
    readonly property var outputs: route.outputs || []
    readonly property var sourcePeaks: route.sourcePeakDb || []

    function maxPeak(list) {
        var m = -120
        for (var i = 0; i < (list ? list.length : 0); ++i)
            m = Math.max(m, list[i])
        return m
    }
    function sourceLabel(src) {
        if (!src) return "—"
        if (src.startsWith("tone:")) return qsTr("Tom de teste ") + src.substring(5) + " Hz"
        if (src === "system") return qsTr("Todo o som do sistema")
        if (src.startsWith("app:")) return qsTr("Programa: ") + (page.route.sourceName || src.substring(4))
        if (src.startsWith("click:")) return qsTr("Cliques de sincronia")
        var kind = src.startsWith("loopback:") ? qsTr("Loopback de ") : qsTr("Entrada ")
        var ref = src.substring(src.indexOf(":") + 1)
        var dev = page.service.devices.find(d => d.id === ref || String(d.index) === ref)
        return kind + (dev ? dev.name : ref)
    }
    function layoutName(ch) {
        return ch === 1 ? "mono" : ch === 2 ? qsTr("estéreo") : ch === 6 ? "5.1" : ch === 8 ? "7.1" : ch + qsTr(" canais")
    }
    function khz(rate) { return (rate / 1000).toFixed(rate % 1000 === 0 ? 0 : 1) + " kHz" }
    // "44.1 kHz estéreo · convertido de 48 kHz · deriva -12 ppm · buffer 26 ms"
    function formatLine(o) {
        var parts = [khz(o.sampleRate) + " " + layoutName(o.channels)]
        if (o.sourceRate > 0 && (o.sourceRate !== o.sampleRate || o.sourceChannels !== o.channels))
            parts.push(qsTr("convertido de ") + khz(o.sourceRate)
                       + (o.sourceChannels !== o.channels ? " " + layoutName(o.sourceChannels) : ""))
        if (o.sourceRate > 0 && Math.abs(o.driftPpm) >= 5)
            parts.push(qsTr("deriva ") + (o.driftPpm > 0 ? "+" : "") + o.driftPpm.toFixed(0) + " ppm")
        if (o.latencyMs > 0)
            parts.push(qsTr("latência ~") + o.latencyMs.toFixed(0) + " ms"
                       + (o.syncDelayMs > 0 ? qsTr(" (sincronia +") + o.syncDelayMs.toFixed(0) + " ms)" : ""))
        return parts.join("  ·  ")
    }
    function formatUptime(s) {
        var h = Math.floor(s / 3600), m = Math.floor((s % 3600) / 60)
        return h > 0 ? h + " h " + m + " min" : m + " min " + (s % 60) + " s"
    }

    contentWidth: availableWidth
    clip: true

    ColumnLayout {
        width: page.availableWidth
        spacing: Theme.gap

        GridLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 28
            Layout.rightMargin: 28
            columns: 3
            columnSpacing: Theme.gap
            rowSpacing: Theme.gap

            Card {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                title: qsTr("Serviço de áudio")
                highlighted: page.service.connected

                Label {
                    text: page.service.connected ? qsTr("Em execução") : qsTr("Desconectado")
                    color: page.service.connected ? Theme.ok : Theme.danger
                    font.pixelSize: 22
                    font.weight: Font.DemiBold
                }
                Label {
                    text: page.service.serviceVersion || "—"
                    color: Theme.textMuted
                    font.pixelSize: 12
                }
                Label {
                    text: qsTr("Backend: ") + (page.service.backend || "—").toUpperCase()
                          + "   ·   " + qsTr("Ativo há ") + page.formatUptime(page.service.uptimeSeconds)
                    color: Theme.textMuted
                    font.pixelSize: 12
                }
                Item { implicitHeight: 4 }
            }

            Card {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                title: qsTr("Rota")
                highlighted: page.service.routeActive

                Label {
                    text: page.service.routeActive ? page.sourceLabel(page.route.source) : qsTr("Nenhuma rota ativa")
                    color: Theme.text
                    font.pixelSize: 16
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                }
                Label {
                    text: page.service.routeActive
                          ? page.outputs.length + qsTr(" saída(s) simultânea(s)")
                          : qsTr("Escolha uma fonte e as saídas em Roteamento")
                    color: Theme.textMuted
                    font.pixelSize: 12
                }
                RowLayout {
                    Button {
                        text: page.service.routeActive ? qsTr("Parar") : qsTr("Configurar rota")
                        highlighted: !page.service.routeActive
                        flat: page.service.routeActive
                        onClicked: page.service.routeActive ? page.service.stopRoute() : page.openPage(2)
                    }
                }
            }

            Card {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                title: qsTr("Fonte")
                subtitle: page.route.sourceConnected === false ? qsTr("Desconectada: ") + page.route.sourceError : ""

                Repeater {
                    model: page.sourcePeaks.length > 0 ? page.sourcePeaks : [-120, -120]
                    RowLayout {
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        Label { text: index === 0 ? "L" : (index === 1 ? "R" : String(index + 1)); color: Theme.textMuted; font.pixelSize: 11 }
                        LevelMeter { Layout.fillWidth: true; db: modelData }
                        Label {
                            text: modelData <= -119 ? "-∞" : modelData.toFixed(1)
                            color: Theme.textMuted
                            font.family: Theme.mono
                            font.pixelSize: 11
                            Layout.preferredWidth: 38
                            horizontalAlignment: Text.AlignRight
                        }
                    }
                }
                Label {
                    text: page.route.source && page.route.source.startsWith("tone:")
                          ? qsTr("Tom gerado em cada saída") : (page.service.routeActive ? qsTr("Nível capturado antes do processamento") : "")
                    color: Theme.textDim
                    font.pixelSize: 11
                }
            }
        }

        Label {
            Layout.leftMargin: 28
            Layout.topMargin: 6
            text: qsTr("Saídas")
            color: Theme.text
            font.pixelSize: 16
            font.weight: Font.DemiBold
        }

        Label {
            visible: page.outputs.length === 0
            Layout.leftMargin: 28
            text: qsTr("Quando uma rota estiver ativa, cada saída aparece aqui com seus medidores.")
            color: Theme.textMuted
        }

        GridLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 28
            Layout.rightMargin: 28
            Layout.bottomMargin: 28
            columns: 2
            columnSpacing: Theme.gap
            rowSpacing: Theme.gap

            Repeater {
                model: page.outputs
                Card {
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    title: modelData.name
                    subtitle: modelData.running
                              ? page.formatLine(modelData)
                              : qsTr("Desconectado — volta sozinho quando o dispositivo retornar")
                    highlighted: modelData.running && page.maxPeak(modelData.peakDb) > -60

                    Repeater {
                        model: modelData.peakDb
                        RowLayout {
                            required property var modelData
                            required property int index
                            Layout.fillWidth: true
                            Label { text: index === 0 ? "L" : (index === 1 ? "R" : String(index + 1)); color: Theme.textMuted; font.pixelSize: 11 }
                            LevelMeter { Layout.fillWidth: true; db: modelData }
                            Label {
                                text: modelData <= -119 ? "-∞" : modelData.toFixed(1)
                                color: Theme.textMuted
                                font.family: Theme.mono
                                font.pixelSize: 11
                                Layout.preferredWidth: 38
                                horizontalAlignment: Text.AlignRight
                            }
                        }
                    }
                    Label {
                        text: qsTr("Falhas: ") + modelData.underruns + "   ·   " + qsTr("Descartes: ") + modelData.overruns
                              + (modelData.error ? "   ·   " + modelData.error : "")
                        color: modelData.error ? Theme.danger : Theme.textDim
                        font.pixelSize: 11
                    }
                }
            }
        }
    }
}
