import QtQuick
import EqualizerX

// Rotating tesseract (4D hypercube): rotation in the XW and YZ planes, projected
// 4D -> 3D -> 2D. Edge color goes from cyan to violet along the W axis.
Canvas {
    id: root

    property real angle: 0
    property real speed: 1.0          // revolutions per ~10 s
    property bool running: true
    property real lineWidth: Math.max(1.2, Math.min(width, height) / 90)
    property real scaleFactor: 0.22
    property color colorA: Theme.cyan
    property color colorB: Theme.violet
    property real intensity: 1.0      // 0..1, fades the drawing

    readonly property var vertices: {
        var v = []
        for (var i = 0; i < 16; ++i)
            v.push([(i & 1) ? 1 : -1, (i & 2) ? 1 : -1, (i & 4) ? 1 : -1, (i & 8) ? 1 : -1])
        return v
    }
    readonly property var edges: {
        var e = []
        for (var i = 0; i < 16; ++i)
            for (var b = 0; b < 4; ++b) {
                var j = i ^ (1 << b)
                if (j > i)
                    e.push([i, j])
            }
        return e
    }

    onAngleChanged: requestPaint()
    onIntensityChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()

    NumberAnimation on angle {
        from: 0
        to: Math.PI * 2
        duration: 10000 / Math.max(root.speed, 0.01)
        loops: Animation.Infinite
        running: root.running && root.visible
    }

    function mix(a, b, t) { return a * (1 - t) + b * t }

    onPaint: {
        var ctx = getContext("2d")
        ctx.reset()
        var s = Math.min(width, height) * scaleFactor
        var cx = width / 2, cy = height / 2
        var a = angle, b = angle * 0.62
        var ca = Math.cos(a), sa = Math.sin(a), cb = Math.cos(b), sb = Math.sin(b)
        var pts = []
        for (var i = 0; i < 16; ++i) {
            var p = vertices[i]
            var x1 = p[0] * ca - p[3] * sa, w1 = p[0] * sa + p[3] * ca
            var y1 = p[1] * cb - p[2] * sb, z1 = p[1] * sb + p[2] * cb
            var f4 = 2.4 / (3.2 - w1)
            var f3 = 3.0 / (4.5 - z1 * f4)
            pts.push([cx + x1 * f4 * f3 * s, cy + y1 * f4 * f3 * s, (w1 + 1.5) / 3.0])
        }
        ctx.lineCap = "round"
        ctx.lineWidth = lineWidth
        for (var k = 0; k < edges.length; ++k) {
            var p1 = pts[edges[k][0]], p2 = pts[edges[k][1]]
            var t = Math.max(0, Math.min(1, (p1[2] + p2[2]) / 2))
            var r = Math.round(255 * mix(colorA.r, colorB.r, t))
            var g = Math.round(255 * mix(colorA.g, colorB.g, t))
            var bl = Math.round(255 * mix(colorA.b, colorB.b, t))
            ctx.strokeStyle = "rgba(" + r + "," + g + "," + bl + "," + (intensity * (0.45 + 0.55 * t)) + ")"
            ctx.beginPath()
            ctx.moveTo(p1[0], p1[1])
            ctx.lineTo(p2[0], p2[1])
            ctx.stroke()
        }
        for (var n = 0; n < 16; ++n) {
            ctx.fillStyle = "rgba(230,250,255," + (intensity * (0.4 + 0.6 * pts[n][2])) + ")"
            ctx.beginPath()
            ctx.arc(pts[n][0], pts[n][1], lineWidth * 1.4, 0, Math.PI * 2)
            ctx.fill()
        }
    }
}
