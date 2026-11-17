import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EqualizerX

ScrollView {
    id: page

    required property var service

    contentWidth: availableWidth
    clip: true

    ColumnLayout {
        width: page.availableWidth
        spacing: Theme.gap

        Card {
            Layout.fillWidth: true
            Layout.leftMargin: 28
            Layout.rightMargin: 28
            title: qsTr("Sobre")
            Label { text: "EqualizerX " + Qt.application.version + " — Tesseract Studio"; color: Theme.text }
            Label { text: qsTr("Serviço: ") + (page.service.serviceVersion || "—"); color: Theme.textMuted; font.pixelSize: 12 }
            Label { text: qsTr("Backend de áudio: ") + (page.service.backend || "—").toUpperCase(); color: Theme.textMuted; font.pixelSize: 12 }
        }

        Card {
            Layout.fillWidth: true
            Layout.leftMargin: 28
            Layout.rightMargin: 28
            title: qsTr("Segundo plano")
            subtitle: qsTr("A interface é só um painel de controle: fechar a janela mantém o EqualizerX na bandeja e o áudio continua.")

            RowLayout {
                Button {
                    text: qsTr("Encerrar serviço de áudio")
                    flat: true
                    enabled: page.service.connected
                    onClicked: page.service.shutdownService()
                }
                Button {
                    text: qsTr("Iniciar serviço")
                    flat: true
                    enabled: !page.service.connected
                    onClicked: page.service.startService()
                }
            }
            Label {
                text: qsTr("Log do serviço: ") + page.service.logFilePath()
                color: Theme.textDim
                font.pixelSize: 11
                wrapMode: Text.WrapAnywhere
                Layout.fillWidth: true
            }
        }

        Card {
            Layout.fillWidth: true
            Layout.leftMargin: 28
            Layout.rightMargin: 28
            Layout.bottomMargin: 28
            title: qsTr("Próximas fases")
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.textMuted
                font.pixelSize: 12
                text: qsTr("• Presets salvos e perfis por dispositivo (SQLite)\n"
                         + "• Inicialização automática com o sistema\n"
                         + "• Dispositivo virtual “EqualizerX” na lista de som do Windows\n"
                         + "• Conversão de taxa de amostragem entre dispositivos diferentes\n"
                         + "• Áudio espacial 5.1 / 7.1, plugins VST3 e Tesseract Player")
            }
        }
    }
}
