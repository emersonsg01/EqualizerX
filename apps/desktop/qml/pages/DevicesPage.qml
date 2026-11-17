import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EqualizerX

ScrollView {
    id: page

    required property var service
    property string selectedDevice
    signal editDevice(string id)

    contentWidth: availableWidth
    clip: true

    component DeviceList: Card {
        id: list
        property string direction
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.alignment: Qt.AlignTop

        Repeater {
            model: page.service.devices.filter(d => d.direction === list.direction)
            Rectangle {
                id: row
                required property var modelData
                readonly property bool editing: modelData.id === page.selectedDevice
                Layout.fillWidth: true
                implicitHeight: 62
                radius: 10
                color: editing ? Theme.panelHover : (hover.containsMouse ? Theme.panelAlt : "transparent")
                border.color: editing ? Theme.cyan : "transparent"

                MouseArea { id: hover; anchors.fill: parent; hoverEnabled: true }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 10
                    spacing: 12

                    Label {
                        text: list.direction === "render" ? "🔊" : "🎙"
                        font.pixelSize: 18
                    }
                    ColumnLayout {
                        spacing: 2
                        Layout.fillWidth: true
                        RowLayout {
                            spacing: 8
                            Layout.fillWidth: true
                            Label {
                                text: row.modelData.name
                                color: Theme.text
                                font.pixelSize: 14
                                elide: Text.ElideRight
                                Layout.fillWidth: true
                                Layout.maximumWidth: implicitWidth
                            }
                            Rectangle {
                                visible: row.modelData.default
                                implicitWidth: defLabel.implicitWidth + 12
                                implicitHeight: 18
                                radius: 9
                                color: Qt.rgba(0.55, 0.36, 0.96, 0.18)
                                Label { id: defLabel; anchors.centerIn: parent; text: qsTr("padrão"); color: Theme.violet; font.pixelSize: 10 }
                            }
                        }
                        Label {
                            text: "#" + row.modelData.index + "   ·   " + row.modelData.channels + qsTr(" canais") + "   ·   "
                                  + (row.modelData.sampleRate / 1000).toFixed(1) + " kHz"
                            color: Theme.textMuted
                            font.pixelSize: 11
                        }
                    }
                    Item { Layout.fillWidth: true; visible: list.direction !== "render" }
                    Button {
                        visible: list.direction === "render"
                        Layout.preferredWidth: 112
                        text: row.editing ? qsTr("Editando") : qsTr("Equalizar")
                        flat: true
                        enabled: !row.editing
                        onClicked: page.editDevice(row.modelData.id)
                    }
                }
            }
        }
    }

    ColumnLayout {
        width: page.availableWidth
        spacing: Theme.gap

        RowLayout {
            Layout.leftMargin: 28
            Layout.rightMargin: 28
            Label {
                text: qsTr("Cada saída tem sua própria cadeia de EQ e efeitos, independente das outras.")
                color: Theme.textMuted
                Layout.fillWidth: true
            }
            Button {
                text: qsTr("Atualizar")
                flat: true
                onClicked: page.service.refreshDevices()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 28
            Layout.rightMargin: 28
            Layout.bottomMargin: 28
            spacing: Theme.gap

            DeviceList { title: qsTr("Saídas"); direction: "render" }
            DeviceList { title: qsTr("Entradas"); direction: "capture" }
        }
    }
}
