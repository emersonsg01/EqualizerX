import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import EqualizerX

// Surround / Spatial (spec 12.1): the scene seen from above. Drag the sound
// around the listener to set direction and distance; the two dots are the
// virtual speakers the stereo signal is rendered from (binaural, for headphones).
ScrollView {
    id: page

    required property var service
    required property string device

    function get(path, def) {
        var v = service.params[path.replace(/\./g, "_")]
        return v !== undefined ? v : def
    }
    function set(path, value) { service.setParam(device, path, value) }

    readonly property bool on: get("spatial.enabled", 0) >= 0.5
    readonly property real azimuth: get("spatial.azimuth", 0)
    readonly property real spread: get("spatial.width", 30)
    readonly property real distance: get("spatial.distance", 1)
    readonly property real elevation: get("spatial.elevation", 0)
    readonly property bool binaural: get("spatial.binaural", 1) >= 0.5

    contentWidth: availableWidth
    clip: true

    Connections {
        target: page.service
        function onParamChanged(path) { if (path.startsWith("spatial.")) scene.requestPaint() }
        function onParamsLoaded() { scene.requestPaint() }
    }

    RowLayout {
        width: page.availableWidth
        spacing: Theme.gap

        Card {
            Layout.fillWidth: true
            Layout.preferredWidth: 3
            Layout.alignment: Qt.AlignTop
            Layout.leftMargin: 28
            Layout.bottomMargin: 28
            title: qsTr("Cena espacial")
            subtitle: page.binaural
                      ? qsTr("Para fones: o som vem de alto-falantes virtuais à sua frente, não de dentro da cabeça. Arraste para mudar direção e distância.")
                      : qsTr("Sem binaural: só distância, sala e balanço (bom para caixas de som).")
            highlighted: page.on
            headerItems: [
                Switch {
                    checked: page.on
                    onToggled: page.set("spatial.enabled", checked ? 1 : 0)
                }
            ]

            Canvas {
                id: scene
                Layout.fillWidth: true
                Layout.preferredHeight: 420
                opacity: page.on ? 1.0 : 0.45

                readonly property real maxRadius: Math.min(width, height) / 2 - 24
                // Distance 0.5..20 m on a log scale.
                function radiusFor(d) { return maxRadius * Math.log(d / 0.5) / Math.log(40) * 0.85 + maxRadius * 0.12 }
                function distanceFor(r) {
                    const t = Math.max(0, (r - maxRadius * 0.12) / (maxRadius * 0.85))
                    return Math.min(20, Math.max(0.5, 0.5 * Math.pow(40, t)))
                }

                onPaint: {
                    const ctx = getContext("2d")
                    const cx = width / 2, cy = height / 2
                    ctx.reset()
                    // Distance rings: 1, 2, 5, 10, 20 m
                    ctx.strokeStyle = Theme.border
                    ctx.fillStyle = Theme.textDim
                    ctx.font = "11px sans-serif"
                    for (const d of [1, 2, 5, 10, 20]) {
                        const r = radiusFor(d)
                        ctx.beginPath(); ctx.arc(cx, cy, r, 0, 2 * Math.PI); ctx.stroke()
                        ctx.fillText(d + " m", cx + 4, cy - r - 3)
                    }
                    // Axes and labels
                    ctx.beginPath(); ctx.moveTo(cx, cy - maxRadius); ctx.lineTo(cx, cy + maxRadius)
                    ctx.moveTo(cx - maxRadius, cy); ctx.lineTo(cx + maxRadius, cy); ctx.stroke()
                    ctx.fillStyle = Theme.textMuted
                    ctx.fillText(qsTr("frente"), cx - 16, cy - maxRadius - 6)
                    ctx.fillText(qsTr("atrás"), cx - 14, cy + maxRadius + 16)

                    const r = radiusFor(page.distance)
                    const toXY = (deg) => {
                        const a = deg * Math.PI / 180
                        return { x: cx + r * Math.sin(a), y: cy - r * Math.cos(a) }
                    }
                    // Sound direction
                    const s = toXY(page.azimuth)
                    ctx.strokeStyle = Theme.cyan
                    ctx.globalAlpha = 0.35
                    ctx.beginPath(); ctx.moveTo(cx, cy); ctx.lineTo(s.x, s.y); ctx.stroke()
                    ctx.globalAlpha = 1
                    // Virtual speakers (L, R)
                    const sides = page.binaural ? [[-1, "L"], [1, "R"]] : [[0, "●"]]
                    for (const [k, label] of sides) {
                        const p = toXY(page.azimuth + k * page.spread)
                        const grad = ctx.createRadialGradient(p.x, p.y, 2, p.x, p.y, 22)
                        grad.addColorStop(0, Theme.cyan); grad.addColorStop(1, "transparent")
                        ctx.fillStyle = grad
                        ctx.beginPath(); ctx.arc(p.x, p.y, 22, 0, 2 * Math.PI); ctx.fill()
                        ctx.fillStyle = Theme.bg
                        ctx.beginPath(); ctx.arc(p.x, p.y, 9, 0, 2 * Math.PI); ctx.fill()
                        ctx.fillStyle = Theme.text
                        ctx.font = "bold 11px sans-serif"
                        ctx.fillText(label, p.x - 4, p.y + 4)
                    }
                    // Listener (head seen from above, nose to the front)
                    ctx.fillStyle = Theme.violet
                    ctx.beginPath(); ctx.arc(cx, cy, 13, 0, 2 * Math.PI); ctx.fill()
                    ctx.beginPath(); ctx.moveTo(cx - 5, cy - 11); ctx.lineTo(cx, cy - 20); ctx.lineTo(cx + 5, cy - 11); ctx.fill()
                    ctx.fillRect(cx - 16, cy - 4, 4, 8); ctx.fillRect(cx + 12, cy - 4, 4, 8)
                }

                MouseArea {
                    anchors.fill: parent
                    enabled: page.on
                    cursorShape: Qt.CrossCursor
                    function apply(mx, my) {
                        const dx = mx - width / 2, dy = my - height / 2
                        const az = Math.atan2(dx, -dy) * 180 / Math.PI
                        page.set("spatial.azimuth", Math.round(az))
                        page.set("spatial.distance", Math.round(scene.distanceFor(Math.hypot(dx, dy)) * 10) / 10)
                    }
                    onPressed: (m) => apply(m.x, m.y)
                    onPositionChanged: (m) => { if (pressed) apply(m.x, m.y) }
                }
            }

            RowLayout {
                spacing: 8
                Label { text: qsTr("Atalhos:"); color: Theme.textMuted }
                Button { flat: true; text: qsTr("À frente"); onClicked: { page.set("spatial.azimuth", 0); page.set("spatial.distance", 1) } }
                Button { flat: true; text: qsTr("Palco largo"); onClicked: { page.set("spatial.azimuth", 0); page.set("spatial.width", 60); page.set("spatial.distance", 2) } }
                Button { flat: true; text: qsTr("Sala grande"); onClicked: { page.set("spatial.room", 0.6); page.set("spatial.room_size", 0.85); page.set("spatial.distance", 4) } }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.preferredWidth: 2
            Layout.alignment: Qt.AlignTop
            Layout.rightMargin: 28
            Layout.bottomMargin: 28
            spacing: Theme.gap

            Card {
                Layout.fillWidth: true
                title: qsTr("Posição")
                Switch {
                    text: qsTr("Binaural (HRTF) — para fones")
                    checked: page.binaural
                    onToggled: page.set("spatial.binaural", checked ? 1 : 0)
                }
                ParamSlider { service: page.service; device: page.device; path: "spatial.azimuth"; label: qsTr("Direção"); from: -180; to: 180; stepSize: 1; unit: "°"; decimals: 0 }
                ParamSlider { service: page.service; device: page.device; path: "spatial.width"; label: qsTr("Abertura dos alto-falantes"); from: 10; to: 90; stepSize: 1; unit: "°"; decimals: 0 }
                ParamSlider { service: page.service; device: page.device; path: "spatial.elevation"; label: qsTr("Altura"); from: -40; to: 60; stepSize: 1; unit: "°"; decimals: 0 }
                ParamSlider { service: page.service; device: page.device; path: "spatial.distance"; label: qsTr("Distância"); from: 0.5; to: 20; stepSize: 0.1; unit: "m" }
                ParamSlider { service: page.service; device: page.device; path: "spatial.balance"; label: qsTr("Balanço (E ↔ D)"); from: -1; to: 1; stepSize: 0.01; scale: 100; unit: "%"; decimals: 0 }
            }

            Card {
                Layout.fillWidth: true
                title: qsTr("Sala")
                subtitle: qsTr("Ambiência simulada; aumenta com a distância.")
                ParamSlider { service: page.service; device: page.device; path: "spatial.room"; label: qsTr("Quantidade"); from: 0; to: 1; scale: 100; unit: "%"; decimals: 0 }
                ParamSlider { service: page.service; device: page.device; path: "spatial.room_size"; label: qsTr("Tamanho"); from: 0; to: 1; scale: 100; unit: "%"; decimals: 0 }
                ParamSlider { service: page.service; device: page.device; path: "spatial.damping"; label: qsTr("Abafamento"); from: 0; to: 1; scale: 100; unit: "%"; decimals: 0 }
            }

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.textMuted
                font.pixelSize: 12
                text: qsTr("Fontes 5.1 e 7.1 tocadas em fones estéreo com o binaural ligado são virtualizadas canal a canal (centro, laterais e traseiras nas posições padrão).")
            }
        }
    }
}
