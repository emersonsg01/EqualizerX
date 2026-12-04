import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EqualizerX

Rectangle {
    id: root

    required property var service
    property int currentIndex: 0
    property var pages: []
    signal navigate(int index)
    signal toggleMini()

    color: "#090d15"
    implicitWidth: 236

    Rectangle {
        anchors { top: parent.top; bottom: parent.bottom; right: parent.right }
        width: 1
        color: Theme.border
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: 18
        anchors.bottomMargin: 16
        spacing: 4

        RowLayout {
            Layout.leftMargin: 16
            Layout.bottomMargin: 18
            spacing: 10
            Image {
                source: "qrc:/qt/qml/EqualizerX/icons/tesseract_equalizer_256.png"
                Layout.preferredWidth: 44
                Layout.preferredHeight: 44
                sourceSize: Qt.size(88, 88)
                smooth: true
                mipmap: true
            }
            ColumnLayout {
                spacing: 0
                Label {
                    text: "Tesseract Equalizer"
                    color: Theme.text
                    font.pixelSize: 16
                    font.weight: Font.DemiBold
                    font.letterSpacing: 0.5
                }
                Label {
                    text: "TESSERACT STUDIO"
                    color: Theme.violet
                    font.pixelSize: 9
                    font.letterSpacing: 2.5
                }
            }
        }

        Repeater {
            model: root.pages
            NavButton {
                required property var modelData
                required property int index
                Layout.fillWidth: true
                text: modelData.title
                glyph: modelData.glyph
                active: root.currentIndex === index
                onClicked: root.navigate(index)
            }
        }

        Item { Layout.fillHeight: true }

        NavButton {
            Layout.fillWidth: true
            text: qsTr("Janela flutuante")
            glyph: "⧉"
            onClicked: root.toggleMini()
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.leftMargin: 14
            Layout.rightMargin: 14
            Layout.topMargin: 8
            implicitHeight: 52
            radius: 12
            color: Theme.panel
            border.color: Theme.border

            RowLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 10
                Rectangle {
                    width: 9; height: 9; radius: 5
                    color: root.service.connected ? Theme.ok : Theme.danger
                    SequentialAnimation on opacity {
                        running: !root.service.connected
                        loops: Animation.Infinite
                        NumberAnimation { to: 0.3; duration: 600 }
                        NumberAnimation { to: 1; duration: 600 }
                    }
                }
                ColumnLayout {
                    spacing: 0
                    Layout.fillWidth: true
                    Label {
                        text: root.service.connected ? qsTr("Serviço ativo") : qsTr("Conectando…")
                        color: Theme.text
                        font.pixelSize: 12
                    }
                    Label {
                        text: root.service.connected
                              ? (root.service.backend.toUpperCase() + (root.service.routeActive ? " · rota ativa" : " · ocioso"))
                              : qsTr("iniciando o serviço de áudio")
                        color: Theme.textMuted
                        font.pixelSize: 10
                    }
                }
            }
        }
    }
}
