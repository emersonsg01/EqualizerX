import QtQuick
import EqualizerX

// Visual metronome for aligning a device's sound with the screen.
//
// Every beat the core flashes, a ring bursts outward and the tesseract lights up
// at the exact moment the click *should be heard*: click emission time (shared
// steady clock) + `offsetMs`. A hand sweeping towards the top lets the eye
// anticipate the beat, which makes small offsets (20-30 ms) easy to judge.
Item {
    id: root

    required property var service
    property string startNs: ""      // click origin reported by the service
    property real intervalMs: 1000   // 60 bpm
    property real offsetMs: 0        // when the flash happens relative to emission
    property bool running: visible && startNs !== ""

    // 0..1 position inside the current beat (0 = the beat), and flash intensity.
    property real phase: 0
    readonly property real flash: running ? Math.max(0, 1 - phase / 0.09) : 0
    property int beat: -1

    implicitWidth: 320
    implicitHeight: 320

    FrameAnimation {
        running: root.running
        onTriggered: {
            const t = root.service.millisecondsSince(root.startNs) - root.offsetMs
            if (t < 0) { root.phase = 0.999; return }
            const k = Math.floor(t / root.intervalMs)
            root.phase = (t - k * root.intervalMs) / root.intervalMs
            if (k !== root.beat) {
                root.beat = k
                burst.restart()
            }
            dial.requestPaint()
        }
    }

    // Expanding ring on every beat
    Rectangle {
        id: ring
        anchors.centerIn: parent
        width: 120; height: width; radius: width / 2
        color: "transparent"
        border.width: 3
        border.color: Theme.cyan
        opacity: 0
        ParallelAnimation {
            id: burst
            NumberAnimation { target: ring; property: "width"; from: 120; to: Math.min(root.width, root.height); duration: 450; easing.type: Easing.OutCubic }
            NumberAnimation { target: ring; property: "opacity"; from: 0.9; to: 0; duration: 450 }
        }
    }

    // Dial: track + hand sweeping clockwise to 12 o'clock, beat tick at the top
    Canvas {
        id: dial
        anchors.centerIn: parent
        width: Math.min(root.width, root.height) * 0.78
        height: width
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const c = width / 2, r = width / 2 - 8
            ctx.lineWidth = 6
            ctx.strokeStyle = "rgba(125,139,163,0.18)"
            ctx.beginPath(); ctx.arc(c, c, r, 0, 2 * Math.PI); ctx.stroke()

            const start = -Math.PI / 2
            const end = start + root.phase * 2 * Math.PI
            const grad = ctx.createLinearGradient(0, 0, width, width)
            grad.addColorStop(0, "#22d3ee"); grad.addColorStop(1, "#8b5cf6")
            ctx.strokeStyle = grad
            ctx.lineCap = "round"
            ctx.beginPath(); ctx.arc(c, c, r, start, end); ctx.stroke()

            // hand tip
            const x = c + r * Math.cos(end), y = c + r * Math.sin(end)
            ctx.fillStyle = "#ffffff"
            ctx.beginPath(); ctx.arc(x, y, 7, 0, 2 * Math.PI); ctx.fill()

            // the beat mark at the top
            ctx.fillStyle = root.flash > 0 ? "#ffffff" : "#22d3ee"
            ctx.beginPath(); ctx.arc(c, c - r, 10 + 8 * root.flash, 0, 2 * Math.PI); ctx.fill()
        }
    }

    // Core: glows on the beat
    Rectangle {
        anchors.centerIn: parent
        width: 150 + 40 * root.flash; height: width; radius: width / 2
        color: Qt.rgba(0.13, 0.83, 0.93, 0.08 + 0.55 * root.flash)
        border.width: 2
        border.color: Qt.rgba(0.13, 0.83, 0.93, 0.4 + 0.6 * root.flash)
    }
    TesseractView {
        anchors.centerIn: parent
        width: 150; height: 150
        scaleFactor: 0.27
        speed: 0.5
        intensity: 0.45 + 0.55 * root.flash
    }
}
