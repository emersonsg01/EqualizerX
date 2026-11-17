import QtQuick
import EqualizerX

// Frequency response of the 16-band equalizer (RBJ biquads, same formulas as
// eqx::dsp::BiquadCoefficients), drawn over a log-frequency grid.
Canvas {
    id: root

    required property var service
    property int revision: 0      // bump to repaint
    property int selectedBand: -1
    property real rangeDb: 24
    property real sampleRate: 48000

    onRevisionChanged: requestPaint()
    onSelectedBandChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()

    Connections {
        target: root.service
        function onParamsLoaded() { root.requestPaint() }
        function onParamChanged(path) { if (path.startsWith("eq.")) root.requestPaint() }
    }

    function p(name, def) {
        var v = service.params[name]
        return v !== undefined ? v : def
    }

    function coefficients(type, f, q, gain) {
        var w0 = 2 * Math.PI * Math.min(Math.max(f, 1), sampleRate * 0.49) / sampleRate
        var c = Math.cos(w0), alpha = Math.sin(w0) / (2 * Math.max(q, 0.001))
        var A = Math.pow(10, gain / 40), k = 2 * Math.sqrt(A) * alpha
        var b0, b1, b2, a0, a1, a2
        switch (type) {
        case 1: // low shelf
            b0 = A * ((A + 1) - (A - 1) * c + k); b1 = 2 * A * ((A - 1) - (A + 1) * c); b2 = A * ((A + 1) - (A - 1) * c - k)
            a0 = (A + 1) + (A - 1) * c + k; a1 = -2 * ((A - 1) + (A + 1) * c); a2 = (A + 1) + (A - 1) * c - k; break
        case 2: // high shelf
            b0 = A * ((A + 1) + (A - 1) * c + k); b1 = -2 * A * ((A - 1) + (A + 1) * c); b2 = A * ((A + 1) + (A - 1) * c - k)
            a0 = (A + 1) - (A - 1) * c + k; a1 = 2 * ((A - 1) - (A + 1) * c); a2 = (A + 1) - (A - 1) * c - k; break
        case 3: b0 = (1 - c) / 2; b1 = 1 - c; b2 = b0; a0 = 1 + alpha; a1 = -2 * c; a2 = 1 - alpha; break
        case 4: b0 = (1 + c) / 2; b1 = -(1 + c); b2 = b0; a0 = 1 + alpha; a1 = -2 * c; a2 = 1 - alpha; break
        case 5: b0 = alpha; b1 = 0; b2 = -alpha; a0 = 1 + alpha; a1 = -2 * c; a2 = 1 - alpha; break
        case 6: b0 = 1; b1 = -2 * c; b2 = 1; a0 = 1 + alpha; a1 = -2 * c; a2 = 1 - alpha; break
        case 7: b0 = 1 - alpha; b1 = -2 * c; b2 = 1 + alpha; a0 = 1 + alpha; a1 = -2 * c; a2 = 1 - alpha; break
        default: // peaking
            b0 = 1 + alpha * A; b1 = -2 * c; b2 = 1 - alpha * A; a0 = 1 + alpha / A; a1 = -2 * c; a2 = 1 - alpha / A
        }
        return [b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0]
    }

    function magnitudeDb(co, f) {
        var w = 2 * Math.PI * f / sampleRate
        var cw = Math.cos(w), sw = Math.sin(w), c2 = Math.cos(2 * w), s2 = Math.sin(2 * w)
        var nr = co[0] + co[1] * cw + co[2] * c2, ni = -(co[1] * sw + co[2] * s2)
        var dr = 1 + co[3] * cw + co[4] * c2, di = -(co[3] * sw + co[4] * s2)
        return 10 * Math.log10((nr * nr + ni * ni) / (dr * dr + di * di) + 1e-24)
    }

    function xFor(f) { return width * Math.log(f / 20) / Math.log(20000 / 20) }
    function yFor(db) { return height / 2 - db / rangeDb * (height / 2 - 12) }

    onPaint: {
        var ctx = getContext("2d")
        ctx.reset()

        // Grid
        ctx.strokeStyle = "rgba(125,139,163,0.12)"
        ctx.lineWidth = 1
        ctx.fillStyle = "rgba(125,139,163,0.55)"
        ctx.font = "10px sans-serif"
        var marks = [20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000]
        for (var i = 0; i < marks.length; ++i) {
            var x = xFor(marks[i])
            ctx.beginPath(); ctx.moveTo(x, 0); ctx.lineTo(x, height); ctx.stroke()
            ctx.fillText(Theme.formatHz(marks[i]), x + 3, height - 4)
        }
        for (var db = -rangeDb; db <= rangeDb; db += 6) {
            var y = yFor(db)
            ctx.strokeStyle = db === 0 ? "rgba(125,139,163,0.35)" : "rgba(125,139,163,0.10)"
            ctx.beginPath(); ctx.moveTo(0, y); ctx.lineTo(width, y); ctx.stroke()
            if (db !== -rangeDb)
                ctx.fillText((db > 0 ? "+" : "") + db, 4, y - 3)
        }

        // Response
        var bands = []
        for (var b = 1; b <= 16; ++b) {
            if (p("eq_band" + b + "_enabled", 1) < 0.5)
                continue
            bands.push({
                index: b - 1,
                f: p("eq_band" + b + "_frequency", 1000),
                co: coefficients(Math.round(p("eq_band" + b + "_type", 0)),
                                 p("eq_band" + b + "_frequency", 1000),
                                 p("eq_band" + b + "_q", 1.41),
                                 p("eq_band" + b + "_gain", 0))
            })
        }
        var preamp = p("eq_preamp", 0)
        var eqOn = p("eq_enabled", 1) >= 0.5
        var steps = Math.max(64, Math.round(width / 3))
        var points = []
        for (var s = 0; s <= steps; ++s) {
            var f = 20 * Math.pow(1000, s / steps)
            var total = eqOn ? preamp : 0
            if (eqOn)
                for (var k = 0; k < bands.length; ++k)
                    total += magnitudeDb(bands[k].co, f)
            points.push([xFor(f), yFor(Math.max(-rangeDb, Math.min(rangeDb, total)))])
        }

        var grad = ctx.createLinearGradient(0, 0, 0, height)
        grad.addColorStop(0, "rgba(34,211,238,0.30)")
        grad.addColorStop(0.5, "rgba(59,130,246,0.10)")
        grad.addColorStop(1, "rgba(139,92,246,0.02)")
        ctx.beginPath()
        ctx.moveTo(points[0][0], yFor(0))
        for (var m = 0; m < points.length; ++m)
            ctx.lineTo(points[m][0], points[m][1])
        ctx.lineTo(points[points.length - 1][0], yFor(0))
        ctx.closePath()
        ctx.fillStyle = grad
        ctx.fill()

        var stroke = ctx.createLinearGradient(0, 0, width, 0)
        stroke.addColorStop(0, "#22d3ee")
        stroke.addColorStop(1, "#8b5cf6")
        ctx.strokeStyle = eqOn ? stroke : "rgba(125,139,163,0.6)"
        ctx.lineWidth = 2.4
        ctx.beginPath()
        for (var n = 0; n < points.length; ++n)
            n === 0 ? ctx.moveTo(points[n][0], points[n][1]) : ctx.lineTo(points[n][0], points[n][1])
        ctx.stroke()

        // Band handles
        for (var h = 0; h < bands.length; ++h) {
            var bx = xFor(bands[h].f)
            var gainAt = (eqOn ? preamp : 0)
            for (var q = 0; q < bands.length; ++q)
                gainAt += magnitudeDb(bands[q].co, bands[h].f)
            var by = yFor(Math.max(-rangeDb, Math.min(rangeDb, gainAt)))
            ctx.beginPath()
            ctx.arc(bx, by, bands[h].index === selectedBand ? 6 : 3.5, 0, Math.PI * 2)
            ctx.fillStyle = bands[h].index === selectedBand ? "#ffffff" : "#22d3ee"
            ctx.fill()
        }
    }
}
