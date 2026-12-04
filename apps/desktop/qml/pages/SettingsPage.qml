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
            Label { text: "Tesseract Equalizer " + Qt.application.version; color: Theme.text; font.pixelSize: 16; font.weight: Font.DemiBold }
            Label {
                text: qsTr("Desenvolvido por") + " <a href=\"https://portifolio-henna-omega.vercel.app/\" style=\"color:#22d3ee; text-decoration:none\">Tesseract Studio / Emerson de Souza Gonçalves</a>"
                textFormat: Text.RichText
                color: Theme.textMuted
                font.pixelSize: 13
                onLinkActivated: (link) => Qt.openUrlExternally(link)
                HoverHandler { cursorShape: Qt.PointingHandCursor }
            }
            Label { text: qsTr("Serviço: ") + (page.service.serviceVersion || "—"); color: Theme.textMuted; font.pixelSize: 12 }
            Label { text: qsTr("Backend de áudio: ") + (page.service.backend || "—").toUpperCase(); color: Theme.textMuted; font.pixelSize: 12 }
        }

        Card {
            Layout.fillWidth: true
            Layout.leftMargin: 28
            Layout.rightMargin: 28
            title: qsTr("Segundo plano")
            subtitle: qsTr("A interface é só um painel de controle: fechar a janela mantém o Tesseract Equalizer na bandeja e o áudio continua.")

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
            id: remoteCard
            Layout.fillWidth: true
            Layout.leftMargin: 28
            Layout.rightMargin: 28
            Layout.bottomMargin: 28
            title: qsTr("Controle remoto (celular e TV)")
            subtitle: qsTr("O app Tesseract Equalizer para Android e TV controla este PC pela rede local: rota, volumes, EQ, presets e o Tesseract Player.")

            property var st: ({ enabled: false, running: false, port: 47800, pairing: false, code: "", devices: [], connected: [], addresses: [], error: "" })
            function refresh() {
                page.service.command("REMOTE STATUS", (r) => {
                    if (r.startsWith("OK ")) try { remoteCard.st = JSON.parse(r.substring(3)) } catch (e) {}
                })
            }
            function run(line) { page.service.command(line, () => remoteCard.refresh()) }

            Timer {
                interval: 1500
                repeat: true
                running: page.visible && page.service.connected
                triggeredOnStart: true
                onTriggered: remoteCard.refresh()
            }

            Switch {
                text: remoteCard.st.enabled ? qsTr("Ligado (porta %1)").arg(remoteCard.st.port) : qsTr("Desligado")
                checked: remoteCard.st.enabled
                onToggled: remoteCard.run("REMOTE ENABLE " + (checked ? "on" : "off"))
            }
            Label {
                visible: remoteCard.st.enabled
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.textMuted
                font.pixelSize: 12
                text: qsTr("Endereço deste PC: %1. Se o Windows perguntar, permita o acesso na rede privada.")
                      .arg(remoteCard.st.addresses.join(", ") || "?")
            }
            RowLayout {
                visible: remoteCard.st.enabled
                spacing: 16
                Button {
                    text: remoteCard.st.pairing ? qsTr("Fechar pareamento") : qsTr("Parear um aparelho")
                    highlighted: !remoteCard.st.pairing
                    onClicked: remoteCard.run("REMOTE PAIR " + (remoteCard.st.pairing ? "off" : "on"))
                }
                Label {
                    visible: remoteCard.st.pairing
                    text: remoteCard.st.code.replace(/(\d{3})(\d{3})/, "$1 $2")
                    color: Theme.cyan
                    font.pixelSize: 30
                    font.family: Theme.mono
                    font.letterSpacing: 4
                }
                Label {
                    visible: remoteCard.st.pairing
                    text: qsTr("Digite este código no app (vale 5 min)")
                    color: Theme.textMuted
                }
            }
            Repeater {
                model: remoteCard.st.devices
                delegate: RowLayout {
                    required property string modelData
                    Layout.fillWidth: true
                    Label {
                        text: (remoteCard.st.connected.indexOf(modelData) >= 0 ? "● " : "○ ") + modelData
                        color: remoteCard.st.connected.indexOf(modelData) >= 0 ? Theme.ok : Theme.text
                        Layout.fillWidth: true
                    }
                    Button { text: qsTr("Esquecer"); flat: true; onClicked: remoteCard.run("REMOTE FORGET " + modelData) }
                }
            }
            Label {
                visible: remoteCard.st.error.length > 0
                text: remoteCard.st.error
                color: Theme.danger
            }
        }
    }
}
