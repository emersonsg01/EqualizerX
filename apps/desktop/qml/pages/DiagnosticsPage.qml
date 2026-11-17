import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EqualizerX

Item {
    id: page

    required property var service

    ListModel { id: history }

    function run(line) {
        if (!line.length)
            return
        history.append({ kind: "cmd", line: "> " + line })
        page.service.command(line, function(response) {
            history.append({ kind: response.startsWith("ERROR") ? "err" : "ok",
                             line: response.split(" || ").join("\n  ") })
            log.positionViewAtEnd()
        })
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 28
        anchors.rightMargin: 28
        anchors.bottomMargin: 28
        spacing: Theme.gap

        Label {
            text: qsTr("Console do serviço — os mesmos comandos do eqxctl (help, devices, route status, params default…).")
            color: Theme.textMuted
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: "#05080d"
            radius: Theme.radius
            border.color: Theme.border

            ListView {
                id: log
                anchors.fill: parent
                anchors.margins: 14
                clip: true
                model: history
                spacing: 4
                delegate: Text {
                    required property string kind
                    required property string line
                    width: log.width
                    wrapMode: Text.WrapAnywhere
                    text: line
                    font.family: Theme.mono
                    font.pixelSize: 12
                    color: kind === "cmd" ? Theme.cyan : (kind === "err" ? Theme.danger : Theme.text)
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            TextField {
                id: input
                Layout.fillWidth: true
                placeholderText: qsTr("Comando, ex.: route status")
                font.family: Theme.mono
                onAccepted: { page.run(text); text = "" }
            }
            Button { text: qsTr("Enviar"); highlighted: true; onClicked: { page.run(input.text); input.text = "" } }
            Button { text: qsTr("Limpar"); flat: true; onClicked: history.clear() }
        }
    }
}
