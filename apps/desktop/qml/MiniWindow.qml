import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import EqualizerX

// Floating window (spec 12.2): volume, output, quick EQ preset and meters.
// Frameless, always on top, draggable anywhere.
Window {
    id: mini

    required property var service
    property string device
    property string deviceName
    signal openMain()

    readonly property var params: service.params
    readonly property var output: (service.route.outputs || []).find(o => o.id === device)

    function get(path, def) {
        var v = params[path.replace(/\./g, "_")]
        return v !== undefined ? v : def
    }
    function set(path, value) { service.setParam(device, path, value) }

    width: 380
    height: 236
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    color: "transparent"
    title: "Tesseract Equalizer"

    Material.theme: Material.Dark
    Material.accent: Theme.cyan

    Rectangle {
        anchors.fill: parent
        radius: 18
        color: Qt.rgba(0.05, 0.07, 0.11, 0.97)
        border.color: Theme.border

        DragHandler { target: null; onActiveChanged: if (active) mini.startSystemMove() }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 8

            RowLayout {
                spacing: 10
                TesseractView {
                    Layout.preferredWidth: 34
                    Layout.preferredHeight: 34
                    scaleFactor: 0.26
                    speed: mini.service.routeActive ? 1.2 : 0.3
                }
                ColumnLayout {
                    spacing: 0
                    Layout.fillWidth: true
                    Label { text: "Tesseract Equalizer"; color: Theme.text; font.pixelSize: 14; font.weight: Font.DemiBold }
                    Label {
                        text: mini.deviceName || qsTr("Nenhum dispositivo")
                        color: Theme.textMuted
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }
                ToolButton { text: "⤢"; onClicked: mini.openMain(); ToolTip.visible: hovered; ToolTip.text: qsTr("Abrir janela principal") }
                ToolButton { text: "✕"; onClicked: mini.visible = false }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    LevelMeter { Layout.fillWidth: true; db: mini.output ? mini.output.peakDb[0] : -120 }
                    LevelMeter { Layout.fillWidth: true; db: mini.output && mini.output.peakDb.length > 1 ? mini.output.peakDb[1] : -120 }
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                ToolButton {
                    readonly property bool muted: mini.get("output.mute", 0) >= 0.5
                    text: muted ? "🔇" : "🔊"
                    onClicked: mini.set("output.mute", muted ? 0 : 1)
                }
                Slider {
                    Layout.fillWidth: true
                    from: -60; to: 12; stepSize: 0.5
                    value: mini.get("output.gain", 0)
                    onMoved: mini.set("output.gain", value)
                }
                Label {
                    text: Theme.formatDb(mini.get("output.gain", 0))
                    color: Theme.text
                    font.family: Theme.mono
                    font.pixelSize: 11
                    Layout.preferredWidth: 62
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Switch {
                    text: qsTr("Graves")
                    checked: mini.get("bass_boost.enabled", 0) >= 0.5
                    onToggled: mini.set("bass_boost.enabled", checked ? 1 : 0)
                }
                Switch {
                    text: qsTr("Surround")
                    checked: mini.get("surround.enabled", 0) >= 0.5
                    onToggled: mini.set("surround.enabled", checked ? 1 : 0)
                }
                Item { Layout.fillWidth: true }
                Button {
                    visible: mini.service.routeActive
                    text: qsTr("Parar")
                    flat: true
                    onClicked: mini.service.stopRoute()
                }
            }
        }
    }
}
