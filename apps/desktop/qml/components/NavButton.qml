import QtQuick
import QtQuick.Controls
import EqualizerX

Item {
    id: root

    property string text
    property string glyph
    property bool active: false
    signal clicked()

    implicitHeight: 42
    implicitWidth: 200

    Rectangle {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        radius: 10
        color: root.active ? Theme.panelHover : (mouse.containsMouse ? Theme.panelAlt : "transparent")
        Behavior on color { ColorAnimation { duration: 120 } }

        Rectangle {
            visible: root.active
            width: 3
            height: parent.height - 16
            radius: 2
            anchors.verticalCenter: parent.verticalCenter
            x: 0
            gradient: Gradient {
                GradientStop { position: 0; color: Theme.cyan }
                GradientStop { position: 1; color: Theme.violet }
            }
        }

        Row {
            anchors.verticalCenter: parent.verticalCenter
            x: 16
            spacing: 12
            Label {
                width: 18
                horizontalAlignment: Text.AlignHCenter
                text: root.glyph
                color: root.active ? Theme.cyan : Theme.textMuted
                font.pixelSize: 15
            }
            Label {
                text: root.text
                color: root.active ? Theme.text : Theme.textMuted
                font.pixelSize: 14
                font.weight: root.active ? Font.DemiBold : Font.Normal
            }
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }
}
