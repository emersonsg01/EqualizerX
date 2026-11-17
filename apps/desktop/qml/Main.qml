import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import EqualizerX

ApplicationWindow {
    id: window

    readonly property color graphite: "#0b0f17"
    readonly property color panel: "#121826"
    readonly property color cyan: "#22d3ee"
    readonly property color electric: "#3b82f6"
    readonly property color violet: "#8b5cf6"
    readonly property color muted: "#64748b"

    width: 960
    height: 600
    minimumWidth: 640
    minimumHeight: 420
    visible: true
    title: "EqualizerX"
    color: graphite

    Material.theme: Material.Dark
    Material.accent: cyan
    Material.primary: electric

    ServiceClient {
        id: service
    }

    ColumnLayout {
        anchors.centerIn: parent
        spacing: 28

        ColumnLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 4

            Label {
                Layout.alignment: Qt.AlignHCenter
                text: "EqualizerX"
                color: window.cyan
                font.pixelSize: 52
                font.weight: Font.DemiBold
                font.letterSpacing: 2
            }
            Label {
                Layout.alignment: Qt.AlignHCenter
                text: "by Tesseract Studio"
                color: window.violet
                font.pixelSize: 16
                font.letterSpacing: 4
            }
        }

        Rectangle {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 440
            Layout.preferredHeight: 150
            radius: 16
            color: window.panel
            border.width: 1
            border.color: service.connected ? window.cyan : "#1e293b"

            Behavior on border.color { ColorAnimation { duration: 250 } }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 22
                spacing: 8

                RowLayout {
                    spacing: 10

                    Rectangle {
                        width: 12
                        height: 12
                        radius: 6
                        color: service.connected ? window.cyan : "#ef4444"
                    }
                    Label {
                        text: service.connected ? qsTr("Serviço de áudio conectado")
                                                : qsTr("Serviço de áudio não encontrado")
                        font.pixelSize: 18
                        color: "#e2e8f0"
                    }
                }
                Label {
                    visible: service.connected
                    text: service.serviceVersion
                    color: window.muted
                }
                Label {
                    visible: service.connected
                    text: service.status
                    color: window.muted
                    font.family: "monospace"
                }
                Label {
                    visible: service.lastError.length > 0
                    text: service.lastError
                    color: "#f87171"
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 12

            Button {
                text: qsTr("Iniciar serviço")
                enabled: !service.connected
                highlighted: true
                onClicked: service.startService()
            }
            Button {
                text: qsTr("Encerrar serviço")
                enabled: service.connected
                flat: true
                onClicked: service.shutdownService()
            }
        }

        Label {
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("Fase 01 · Fundação")
            color: "#334155"
        }
    }
}
