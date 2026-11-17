pragma Singleton
import QtQuick

// "Dark Futuristic" identity (spec 12.2): deep graphite, cyan and electric blue,
// violet as secondary accent.
QtObject {
    readonly property color bg: "#06090f"
    readonly property color panel: "#0d131d"
    readonly property color panelAlt: "#121a27"
    readonly property color panelHover: "#172133"
    readonly property color border: "#1c2738"
    readonly property color text: "#e6edf7"
    readonly property color textMuted: "#7d8ba3"
    readonly property color textDim: "#4a566b"
    readonly property color cyan: "#22d3ee"
    readonly property color electric: "#3b82f6"
    readonly property color violet: "#8b5cf6"
    readonly property color ok: "#34d399"
    readonly property color warn: "#fbbf24"
    readonly property color danger: "#f43f5e"

    readonly property int radius: 14
    readonly property int gap: 16
    readonly property string mono: "Consolas"

    function formatHz(hz) {
        return hz >= 1000 ? (hz / 1000).toFixed(hz >= 10000 ? 0 : 1) + "k" : Math.round(hz).toString()
    }
    function formatDb(db) {
        return (db > 0 ? "+" : "") + db.toFixed(1) + " dB"
    }
}
