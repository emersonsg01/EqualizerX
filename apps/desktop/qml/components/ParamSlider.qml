import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EqualizerX

// Slider bound to one device parameter in ServiceClient.params.
ColumnLayout {
    id: root

    required property var service
    required property string device
    required property string path
    property string label
    property real from: 0
    property real to: 1
    property real stepSize: 0
    property string unit: ""
    property int decimals: 1
    property real scale: 1.0           // display multiplier (e.g. 100 for %)

    readonly property string key: path.replace(/\./g, "_")
    readonly property var stored: service.params[key]
    readonly property real current: stored !== undefined ? stored : from

    spacing: 2
    Layout.fillWidth: true

    RowLayout {
        Layout.fillWidth: true
        Label {
            text: root.label
            color: Theme.textMuted
            font.pixelSize: 12
            Layout.fillWidth: true
        }
        Label {
            text: (root.current * root.scale).toFixed(root.decimals) + (root.unit.length ? " " + root.unit : "")
            color: Theme.text
            font.pixelSize: 12
            font.family: Theme.mono
        }
    }
    Slider {
        Layout.fillWidth: true
        from: root.from
        to: root.to
        stepSize: root.stepSize
        value: root.current
        onMoved: root.service.setParam(root.device, root.path, value)
    }
}
