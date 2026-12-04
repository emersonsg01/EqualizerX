import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EqualizerX

ScrollView {
    id: page

    required property var service
    required property string device

    function get(path, def) {
        var v = service.params[path.replace(/\./g, "_")]
        return v !== undefined ? v : def
    }
    function set(path, value) { service.setParam(device, path, value) }

    component EffectCard: Card {
        id: card
        property string effect
        readonly property bool on: page.get(effect + ".enabled", 0) >= 0.5
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.alignment: Qt.AlignTop
        highlighted: on
        headerItems: [
            Switch {
                checked: card.on
                onToggled: page.set(card.effect + ".enabled", checked ? 1 : 0)
            }
        ]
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
            text: qsTr("Ordem do processamento: Equalizador → Bass Boost → Graves → Agudos → Loudness → Surround → Espacial → Plugins → Compressor → Saída → Limitador. Ligar e desligar é suave, sem estalos.")
            color: Theme.textMuted
        }

        GridLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 28
            Layout.rightMargin: 28
            Layout.bottomMargin: 28
            columns: 3
            columnSpacing: Theme.gap
            rowSpacing: Theme.gap

            EffectCard {
                effect: "bass_boost"
                title: qsTr("Bass Boost")
                subtitle: qsTr("Realce de graves (low-shelf)")
                ParamSlider { service: page.service; device: page.device; path: "bass_boost.gain"; label: qsTr("Ganho"); from: 0; to: 18; stepSize: 0.5; unit: "dB" }
                ParamSlider { service: page.service; device: page.device; path: "bass_boost.frequency"; label: qsTr("Frequência"); from: 20; to: 250; stepSize: 1; unit: "Hz"; decimals: 0 }
                ParamSlider { service: page.service; device: page.device; path: "bass_boost.q"; label: qsTr("Inclinação (Q)"); from: 0.3; to: 2; decimals: 2 }
            }

            EffectCard {
                effect: "bass_enhancer"
                title: qsTr("Intensificador de Graves")
                subtitle: qsTr("Graves psicoacústicos para caixas pequenas")
                ParamSlider { service: page.service; device: page.device; path: "bass_enhancer.frequency"; label: qsTr("Corte"); from: 40; to: 250; stepSize: 1; unit: "Hz"; decimals: 0 }
                ParamSlider { service: page.service; device: page.device; path: "bass_enhancer.drive"; label: qsTr("Intensidade"); from: 0; to: 1; scale: 100; unit: "%"; decimals: 0 }
                ParamSlider { service: page.service; device: page.device; path: "bass_enhancer.mix"; label: qsTr("Mistura"); from: 0; to: 1; scale: 100; unit: "%"; decimals: 0 }
            }

            EffectCard {
                effect: "treble_enhancer"
                title: qsTr("Intensificador de Agudos")
                subtitle: qsTr("Excitador harmônico: presença e brilho")
                ParamSlider { service: page.service; device: page.device; path: "treble_enhancer.frequency"; label: qsTr("A partir de"); from: 1000; to: 12000; stepSize: 100; unit: "Hz"; decimals: 0 }
                ParamSlider { service: page.service; device: page.device; path: "treble_enhancer.drive"; label: qsTr("Intensidade"); from: 0; to: 1; scale: 100; unit: "%"; decimals: 0 }
                ParamSlider { service: page.service; device: page.device; path: "treble_enhancer.mix"; label: qsTr("Mistura"); from: 0; to: 1; scale: 100; unit: "%"; decimals: 0 }
            }

            EffectCard {
                id: loudnessCard
                effect: "loudness"
                title: qsTr("Loudness")
                subtitle: page.get("loudness.mode", 0) < 0.5 ? qsTr("Compensa graves e agudos em volume baixo")
                                                             : qsTr("Nivela trechos altos e baixos automaticamente")
                ComboBox {
                    Layout.fillWidth: true
                    model: [qsTr("Compensação (curva de sonoridade)"), qsTr("Equalização de sonoridade")]
                    currentIndex: page.get("loudness.mode", 0) >= 0.5 ? 1 : 0
                    onActivated: page.set("loudness.mode", currentIndex)
                }
                ParamSlider { service: page.service; device: page.device; path: "loudness.amount"; label: qsTr("Quantidade"); from: 0; to: 1; scale: 100; unit: "%"; decimals: 0 }
                ParamSlider {
                    visible: page.get("loudness.mode", 0) < 0.5
                    service: page.service; device: page.device; path: "loudness.volume"; label: qsTr("Volume de escuta"); from: -60; to: 0; stepSize: 1; unit: "dB"; decimals: 0
                }
                ParamSlider {
                    visible: page.get("loudness.mode", 0) >= 0.5
                    service: page.service; device: page.device; path: "loudness.target"; label: qsTr("Nível-alvo"); from: -30; to: -6; stepSize: 1; unit: "dBFS"; decimals: 0
                }
                ParamSlider {
                    visible: page.get("loudness.mode", 0) >= 0.5
                    service: page.service; device: page.device; path: "loudness.max_gain"; label: qsTr("Ganho máximo"); from: 0; to: 24; stepSize: 1; unit: "dB"; decimals: 0
                }
            }

            EffectCard {
                effect: "surround"
                title: qsTr("Surround")
                subtitle: qsTr("Surround virtual: amplia o estéreo e adiciona ambiência")
                ParamSlider { service: page.service; device: page.device; path: "surround.width"; label: qsTr("Largura"); from: 0; to: 2; scale: 100; unit: "%"; decimals: 0 }
                ParamSlider { service: page.service; device: page.device; path: "surround.depth"; label: qsTr("Ambiência"); from: 0; to: 1; scale: 100; unit: "%"; decimals: 0 }
                ParamSlider { service: page.service; device: page.device; path: "surround.delay"; label: qsTr("Atraso"); from: 5; to: 30; stepSize: 0.5; unit: "ms" }
            }

            EffectCard {
                effect: "compressor"
                title: qsTr("Compressor")
                subtitle: qsTr("Reduz a diferença entre trechos altos e baixos")
                ParamSlider { service: page.service; device: page.device; path: "compressor.threshold"; label: qsTr("Limiar"); from: -60; to: 0; stepSize: 0.5; unit: "dB" }
                ParamSlider { service: page.service; device: page.device; path: "compressor.ratio"; label: qsTr("Razão"); from: 1; to: 20; stepSize: 0.1; unit: ":1"; decimals: 1 }
                ParamSlider { service: page.service; device: page.device; path: "compressor.attack"; label: qsTr("Ataque"); from: 0.1; to: 100; stepSize: 0.1; unit: "ms"; decimals: 1 }
                ParamSlider { service: page.service; device: page.device; path: "compressor.release"; label: qsTr("Liberação"); from: 10; to: 1000; stepSize: 5; unit: "ms"; decimals: 0 }
                ParamSlider { service: page.service; device: page.device; path: "compressor.knee"; label: qsTr("Joelho"); from: 0; to: 12; stepSize: 0.5; unit: "dB" }
                ParamSlider { service: page.service; device: page.device; path: "compressor.makeup"; label: qsTr("Ganho de compensação"); from: 0; to: 24; stepSize: 0.5; unit: "dB" }
            }

            EffectCard {
                effect: "limiter"
                title: qsTr("Limitador")
                subtitle: qsTr("Teto absoluto: o som nunca passa deste nível (antecipação de 1,5 ms)")
                ParamSlider { service: page.service; device: page.device; path: "limiter.ceiling"; label: qsTr("Teto"); from: -12; to: 0; stepSize: 0.1; unit: "dBFS"; decimals: 1 }
                ParamSlider { service: page.service; device: page.device; path: "limiter.release"; label: qsTr("Liberação"); from: 10; to: 1000; stepSize: 5; unit: "ms"; decimals: 0 }
            }

            Card {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignTop
                title: qsTr("Saída")
                subtitle: qsTr("Volume final deste dispositivo")
                headerItems: [
                    Switch {
                        text: qsTr("Mudo")
                        checked: page.get("output.mute", 0) >= 0.5
                        onToggled: page.set("output.mute", checked ? 1 : 0)
                    }
                ]
                ParamSlider { service: page.service; device: page.device; path: "output.gain"; label: qsTr("Volume"); from: -60; to: 12; stepSize: 0.5; unit: "dB" }
            }
        }
    }
}
