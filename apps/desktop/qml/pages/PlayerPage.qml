import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EqualizerX

Item {
    ColumnLayout {
        anchors.centerIn: parent
        spacing: 14
        width: Math.min(parent.width - 56, 560)

        TesseractView {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 160
            Layout.preferredHeight: 160
            speed: 0.4
        }
        Label {
            Layout.alignment: Qt.AlignHCenter
            text: "Tesseract Player"
            color: Theme.text
            font.pixelSize: 28
            font.weight: Font.Light
            font.letterSpacing: 2
        }
        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: qsTr("O player multimídia integrado chega na Fase 08 (Media Engine com FFmpeg): biblioteca, playlists, áudio e vídeo. "
                     + "O áudio dele passará pelo mesmo motor, com EQ, efeitos e roteamento para várias saídas.")
            color: Theme.textMuted
        }
    }
}
