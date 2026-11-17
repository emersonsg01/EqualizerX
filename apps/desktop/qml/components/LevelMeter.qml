import QtQuick
import EqualizerX

// Peak meter, -60..0 dBFS. Green -> yellow -> red, with a slowly falling peak marker.
Item {
    id: root

    property real db: -120
    property bool vertical: false
    property real floorDb: -60

    readonly property real level: Math.max(0, Math.min(1, (db - floorDb) / -floorDb))
    property real hold: 0

    implicitWidth: vertical ? 10 : 160
    implicitHeight: vertical ? 120 : 8

    onLevelChanged: if (level > hold) hold = level
    Timer {
        interval: 50; repeat: true; running: root.hold > 0
        onTriggered: root.hold = Math.max(root.level, root.hold - 0.01)
    }

    Rectangle {
        anchors.fill: parent
        radius: Math.min(width, height) / 2
        color: "#0a0f17"
        border.color: Theme.border
        border.width: 1
    }

    Item {
        id: fillArea
        anchors.fill: parent
        anchors.margins: 1
        clip: true

        Rectangle {
            width: root.vertical ? parent.width : parent.width * root.level
            height: root.vertical ? parent.height * root.level : parent.height
            anchors.bottom: parent.bottom
            anchors.left: parent.left
            radius: Math.min(width, height) / 2
            gradient: Gradient {
                orientation: root.vertical ? Gradient.Vertical : Gradient.Horizontal
                GradientStop { position: 0.0; color: root.vertical ? Theme.danger : Theme.cyan }
                GradientStop { position: 0.25; color: root.vertical ? Theme.warn : Theme.cyan }
                GradientStop { position: 0.75; color: root.vertical ? Theme.cyan : Theme.warn }
                GradientStop { position: 1.0; color: root.vertical ? Theme.cyan : Theme.danger }
            }
            Behavior on width { enabled: !root.vertical; NumberAnimation { duration: 70 } }
            Behavior on height { enabled: root.vertical; NumberAnimation { duration: 70 } }
        }

        Rectangle {
            visible: root.hold > 0.01
            color: Theme.text
            opacity: 0.8
            width: root.vertical ? parent.width : 2
            height: root.vertical ? 2 : parent.height
            x: root.vertical ? 0 : parent.width * root.hold - 2
            y: root.vertical ? parent.height * (1 - root.hold) : 0
        }
    }
}
