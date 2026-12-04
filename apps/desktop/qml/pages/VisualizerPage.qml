import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EqualizerX

// Visualizer (spec 12.1): spectrum (1/3 octave) and waveform of what the
// selected device is really playing, after EQ and effects.
Item {
    id: page

    required property var service
    required property string device
    property string deviceName: ""

    property var freqs: []
    property var bands: []
    property var peaks: []
    property var wave: []
    property real rms: -120
    property bool inFlight: false

    Timer {
        interval: 40 // ~25 frames per second
        repeat: true
        running: page.visible && page.service.connected && page.device !== ""
        onTriggered: {
            if (page.inFlight)
                return
            page.inFlight = true
            page.service.command("SPECTRUM " + page.device, (r) => {
                page.inFlight = false
                if (!r.startsWith("OK "))
                    return
                let j
                try { j = JSON.parse(r.substring(3)) } catch (e) { return }
                // Smooth the fall, hold peaks for a moment.
                const prev = page.bands
                const peaks = page.peaks.length === j.bands.length ? page.peaks.slice() : j.bands.map(() => -120)
                page.bands = j.bands.map((v, i) => prev.length === j.bands.length ? Math.max(v, prev[i] - 2.5) : v)
                for (let i = 0; i < peaks.length; ++i)
                    peaks[i] = Math.max(page.bands[i], peaks[i] - 0.6)
                page.peaks = peaks
                page.freqs = j.freqs
                page.wave = j.wave
                page.rms = j.rms
                spectrum.requestPaint()
                scope.requestPaint()
            })
        }
    }

    ColumnLayout {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.leftMargin: 28
        anchors.rightMargin: 28
        spacing: Theme.gap

        Card {
            Layout.fillWidth: true
            title: qsTr("Espectro")
            subtitle: page.deviceName.length > 0 ? qsTr("O que sai em %1, depois do EQ e dos efeitos").arg(page.deviceName) : ""
            headerItems: [
                Label {
                    text: page.rms > -100 ? qsTr("RMS %1 dB").arg(page.rms.toFixed(1)) : qsTr("silêncio")
                    color: Theme.textMuted
                    font.family: Theme.mono
                }
            ]

            Canvas {
                id: spectrum
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(220, page.height - 330)
                readonly property real floorDb: -90
                function yFor(db) { return height - 18 - (Math.max(floorDb, Math.min(6, db)) - floorDb) / (6 - floorDb) * (height - 28) }
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.reset()
                    const n = page.bands.length
                    // Grid every 12 dB
                    ctx.strokeStyle = Theme.border
                    ctx.fillStyle = Theme.textDim
                    ctx.font = "10px sans-serif"
                    for (let db = 0; db >= floorDb; db -= 12) {
                        const y = yFor(db)
                        ctx.beginPath(); ctx.moveTo(34, y); ctx.lineTo(width, y); ctx.stroke()
                        ctx.fillText(db + "", 4, y + 3)
                    }
                    if (n === 0)
                        return
                    const w = (width - 40) / n
                    const grad = ctx.createLinearGradient(0, height, 0, 0)
                    grad.addColorStop(0, Theme.electric)
                    grad.addColorStop(0.7, Theme.cyan)
                    grad.addColorStop(1, Theme.violet)
                    for (let i = 0; i < n; ++i) {
                        const x = 40 + i * w
                        const y = yFor(page.bands[i])
                        ctx.fillStyle = grad
                        ctx.fillRect(x + 2, y, w - 4, height - 18 - y)
                        ctx.fillStyle = Theme.text
                        ctx.fillRect(x + 2, yFor(page.peaks[i]) - 2, w - 4, 2)
                        if (i % 3 === 0) {
                            const f = page.freqs[i]
                            ctx.fillStyle = Theme.textMuted
                            ctx.fillText(f >= 1000 ? (f / 1000).toFixed(f >= 10000 ? 0 : 1) + "k" : Math.round(f) + "", x + 2, height - 4)
                        }
                    }
                }
            }
        }

        Card {
            Layout.fillWidth: true
            title: qsTr("Forma de onda")
            subtitle: qsTr("Últimos ~85 ms")
            Canvas {
                id: scope
                Layout.fillWidth: true
                Layout.preferredHeight: 100
                onPaint: {
                    const ctx = getContext("2d")
                    ctx.reset()
                    const n = page.wave.length
                    const mid = height / 2
                    ctx.strokeStyle = Theme.border
                    ctx.beginPath(); ctx.moveTo(0, mid); ctx.lineTo(width, mid); ctx.stroke()
                    if (n === 0)
                        return
                    ctx.fillStyle = Theme.cyan
                    ctx.globalAlpha = 0.8
                    const w = width / n
                    for (let i = 0; i < n; ++i) {
                        const h = Math.max(1, page.wave[i] * (height - 8))
                        ctx.fillRect(i * w, mid - h / 2, Math.max(1, w - 1), h)
                    }
                }
            }
        }
    }
}
