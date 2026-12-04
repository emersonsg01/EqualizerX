import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import EqualizerX

// Presets (spec 12.1): named sound profiles - EQ, effects, spatial and
// plug-ins (not the device volume or sync). Save, apply to any device,
// export/import as .eqxpreset files.
ScrollView {
    id: page

    required property var service
    required property string device
    property string deviceName: ""

    property var presets: []
    property string selected: ""
    property string message: ""
    property bool messageIsError: false

    function refresh() {
        service.command("PRESET LIST JSON", (r) => {
            if (!r.startsWith("OK "))
                return
            try { page.presets = JSON.parse(r.substring(3)).presets } catch (e) {}
        })
    }
    function report(r, okText) {
        messageIsError = !r.startsWith("OK")
        message = messageIsError ? r.replace(/^ERROR /, "") : okText
        refresh()
    }

    readonly property bool active: visible && service.connected
    onActiveChanged: if (active) refresh()

    FileDialog {
        id: exportDialog
        fileMode: FileDialog.SaveFile
        nameFilters: [qsTr("Preset do Tesseract Equalizer (*.eqxpreset)")]
        defaultSuffix: "eqxpreset"
        onAccepted: {
            const name = page.selected
            page.service.command("PRESET EXPORT " + name, (r) => {
                if (r.startsWith("OK ") && page.service.writeBase64File(selectedFile, r.substring(3)))
                    page.report("OK", qsTr("“%1” exportado.").arg(name))
                else
                    page.report(r.startsWith("OK") ? "ERROR não foi possível gravar o arquivo" : r, "")
            })
        }
    }
    FileDialog {
        id: importDialog
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("Preset do Tesseract Equalizer (*.eqxpreset)"), qsTr("Todos os arquivos (*)")]
        onAccepted: {
            const data = page.service.readBase64File(selectedFile)
            const file = selectedFile.toString()
            const name = decodeURIComponent(file.substring(file.lastIndexOf("/") + 1)).replace(/\.eqxpreset$/i, "")
            page.service.command("PRESET IMPORT " + name + " " + data,
                                 (r) => page.report(r, qsTr("“%1” importado.").arg(name)))
        }
    }

    contentWidth: availableWidth
    clip: true

    RowLayout {
        width: page.availableWidth
        spacing: Theme.gap

        Card {
            Layout.fillWidth: true
            Layout.preferredWidth: 3
            Layout.alignment: Qt.AlignTop
            Layout.leftMargin: 28
            Layout.bottomMargin: 28
            title: qsTr("Presets salvos")
            subtitle: qsTr("Aplicar troca EQ, efeitos, espacial e plugins de %1 — sem estalos, mesmo tocando.").arg(page.deviceName || qsTr("o dispositivo"))

            Label {
                visible: page.presets.length === 0
                text: qsTr("Nenhum preset ainda.")
                color: Theme.textMuted
            }

            Repeater {
                model: page.presets
                delegate: Rectangle {
                    required property string modelData
                    Layout.fillWidth: true
                    implicitHeight: 48
                    radius: 10
                    color: page.selected === modelData ? Theme.panelHover : (hover.hovered ? Theme.panelAlt : "transparent")
                    border.color: page.selected === modelData ? Theme.cyan : "transparent"
                    HoverHandler { id: hover }
                    TapHandler {
                        onTapped: page.selected = modelData
                        onDoubleTapped: page.service.command("PRESET APPLY " + page.device + " " + modelData,
                                                             (r) => { page.report(r, qsTr("“%1” aplicado.").arg(modelData)); page.service.loadParams(page.device) })
                    }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 8
                        Label { text: "★"; color: Theme.violet }
                        Label { text: modelData; color: Theme.text; Layout.fillWidth: true; elide: Text.ElideRight }
                        Button {
                            text: qsTr("Aplicar")
                            highlighted: true
                            onClicked: page.service.command("PRESET APPLY " + page.device + " " + modelData,
                                                            (r) => { page.report(r, qsTr("“%1” aplicado.").arg(modelData)); page.service.loadParams(page.device) })
                        }
                    }
                }
            }

            RowLayout {
                spacing: 8
                Button {
                    text: qsTr("Exportar…")
                    enabled: page.selected.length > 0
                    onClicked: { exportDialog.selectedFile = page.selected + ".eqxpreset"; exportDialog.open() }
                }
                Button { text: qsTr("Importar…"); onClicked: importDialog.open() }
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Excluir")
                    flat: true
                    enabled: page.selected.length > 0
                    onClicked: page.service.command("PRESET DELETE " + page.selected,
                                                    (r) => { page.report(r, qsTr("Preset excluído.")); page.selected = "" })
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.preferredWidth: 2
            Layout.alignment: Qt.AlignTop
            Layout.rightMargin: 28
            spacing: Theme.gap

            Card {
                Layout.fillWidth: true
                title: qsTr("Salvar o som atual")
                subtitle: qsTr("Guarda o EQ, os efeitos, o espacial e os plugins de %1.").arg(page.deviceName || qsTr("o dispositivo"))
                TextField {
                    id: nameField
                    Layout.fillWidth: true
                    placeholderText: qsTr("Nome do preset")
                    onAccepted: saveButton.clicked()
                }
                Button {
                    id: saveButton
                    text: qsTr("Salvar preset")
                    highlighted: true
                    enabled: nameField.text.trim().length > 0
                    onClicked: {
                        const name = nameField.text.trim()
                        page.service.command("PRESET SAVE " + page.device + " " + name,
                                             (r) => { page.report(r, qsTr("“%1” salvo.").arg(name)); page.selected = name })
                        nameField.text = ""
                    }
                }
            }

            Label {
                visible: page.message.length > 0
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: page.messageIsError ? Theme.danger : Theme.ok
                text: page.message
            }
        }
    }
}
