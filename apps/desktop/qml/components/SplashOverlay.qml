import QtQuick
import QtQuick.Controls
import EqualizerX

// Opening animation (spec 12.2): the tesseract forms, rotates and lights up while
// sound waves expand. Runs in parallel with the service connection; it never
// delays the engine.
Rectangle {
    id: root

    color: Theme.bg
    z: 1000

    property real formation: 0   // 0..1: tesseract grows and lights up
    property real textOpacity: 0

    MouseArea { anchors.fill: parent; onClicked: finish.start() } // click to skip

    Repeater {
        model: 3
        Rectangle {
            id: ring
            required property int index
            anchors.centerIn: parent
            width: 120; height: width
            radius: width / 2
            color: "transparent"
            border.width: 2
            border.color: index % 2 ? Theme.violet : Theme.cyan
            opacity: 0

            SequentialAnimation {
                running: true
                PauseAnimation { duration: 500 + ring.index * 280 }
                ParallelAnimation {
                    NumberAnimation { target: ring; property: "width"; from: 120; to: 720; duration: 1500; easing.type: Easing.OutCubic }
                    SequentialAnimation {
                        NumberAnimation { target: ring; property: "opacity"; from: 0; to: 0.7; duration: 200 }
                        NumberAnimation { target: ring; property: "opacity"; to: 0; duration: 1300 }
                    }
                }
            }
        }
    }

    TesseractView {
        anchors.centerIn: parent
        width: 300; height: 300
        scaleFactor: 0.3
        scale: 0.35 + 0.65 * root.formation
        intensity: root.formation
        speed: 1.6
        rotation: (1 - root.formation) * -90
    }

    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.verticalCenter
        anchors.topMargin: 170
        spacing: 6
        opacity: root.textOpacity

        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Tesseract Equalizer"
            color: Theme.text
            font.pixelSize: 40
            font.weight: Font.Light
            font.letterSpacing: 6
        }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "TESSERACT STUDIO"
            color: Theme.violet
            font.pixelSize: 12
            font.letterSpacing: 6
        }
    }

    SequentialAnimation {
        running: true
        NumberAnimation { target: root; property: "formation"; from: 0; to: 1; duration: 1100; easing.type: Easing.OutBack }
        NumberAnimation { target: root; property: "textOpacity"; to: 1; duration: 450 }
        PauseAnimation { duration: 750 }
        ScriptAction { script: finish.start() }
    }

    NumberAnimation {
        id: finish
        target: root
        property: "opacity"
        to: 0
        duration: 450
        onFinished: root.visible = false
    }
}
