import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EqualizerX

// Panel with an optional title row. Children go in the content column.
Rectangle {
    id: root

    property string title: ""
    property string subtitle: ""
    property alias headerItems: headerRow.data
    default property alias content: column.data
    property bool highlighted: false

    color: Theme.panel
    radius: Theme.radius
    border.width: 1
    border.color: highlighted ? Theme.cyan : Theme.border
    implicitHeight: column.implicitHeight + 36 + (title.length > 0 ? header.implicitHeight + 10 : 0)

    Behavior on border.color { ColorAnimation { duration: 200 } }

    RowLayout {
        id: header
        visible: root.title.length > 0
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 18 }
        spacing: 10

        ColumnLayout {
            spacing: 2
            Layout.fillWidth: true
            Label {
                text: root.title
                color: Theme.text
                font.pixelSize: 15
                font.weight: Font.DemiBold
            }
            Label {
                visible: root.subtitle.length > 0
                text: root.subtitle
                color: Theme.textMuted
                font.pixelSize: 12
                wrapMode: Text.Wrap
                Layout.fillWidth: true
            }
        }
        RowLayout { id: headerRow; spacing: 8 }
    }

    ColumnLayout {
        id: column
        anchors {
            left: parent.left; right: parent.right
            top: root.title.length > 0 ? header.bottom : parent.top
            leftMargin: 18; rightMargin: 18
            topMargin: root.title.length > 0 ? 12 : 18
        }
        spacing: 10
    }
}
