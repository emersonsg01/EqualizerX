import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import EqualizerX

// Tesseract Player (spec section 11). The music is decoded by the audio
// service and becomes the route source "player": it goes through the EQ,
// effects and every output like any other sound, and keeps playing with this
// window closed.
Item {
    id: page

    required property var service

    property var st: ({ state: "stopped", index: -1, position: 0, duration: 0, volume: 0, repeat: "off", shuffle: false, queue: [], error: "" })
    property bool seeking: false
    readonly property var current: st.index >= 0 && st.index < st.queue.length ? st.queue[st.index] : null
    readonly property bool playing: st.state === "playing"
    readonly property bool routeIsPlayer: service.routeActive && service.route.source === "player"

    function fmt(t) {
        if (!(t > 0)) return "0:00"
        const m = Math.floor(t / 60), s = Math.floor(t % 60)
        return m + ":" + (s < 10 ? "0" : "") + s
    }
    function refresh() {
        service.command("PLAYER STATUS JSON", (r) => {
            if (!r.startsWith("OK ")) return
            try { page.st = JSON.parse(r.substring(3)) } catch (e) {}
        })
    }
    function run(line) {
        service.command(line, (r) => {
            if (!r.startsWith("OK")) message.text = r.replace(/^ERROR /, "")
            else message.text = ""
            refresh()
        })
    }
    function addPaths(urls) {
        let pending = urls.length
        for (const u of urls)
            service.command("PLAYER ADD " + service.localPath(u), (r) => {
                if (!r.startsWith("OK")) message.text = r.replace(/^ERROR /, "")
                if (--pending === 0) refresh()
            })
    }

    Timer {
        interval: 250
        repeat: true
        running: page.visible && page.service.connected
        triggeredOnStart: true
        onTriggered: page.refresh()
    }

    FileDialog {
        id: filesDialog
        fileMode: FileDialog.OpenFiles
        nameFilters: [qsTr("Áudio e vídeo (*.mp3 *.m4a *.aac *.flac *.wav *.wma *.ogg *.opus *.mp4 *.m4v *.mov *.mkv *.webm *.wmv *.avi)"), qsTr("Todos os arquivos (*)")]
        onAccepted: page.addPaths(selectedFiles)
    }
    FolderDialog {
        id: folderDialog
        onAccepted: page.addPaths([selectedFolder])
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 28
        anchors.rightMargin: 28
        anchors.bottomMargin: 28
        spacing: Theme.gap

        // ---- Now playing
        Card {
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.alignment: Qt.AlignTop
            highlighted: page.playing

            TesseractView {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 180
                Layout.preferredHeight: 180
                speed: page.playing ? 1.0 : 0.15
            }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                text: page.current ? page.current.title : qsTr("Nada tocando")
                color: Theme.text
                font.pixelSize: 22
                font.weight: Font.DemiBold
            }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                text: page.current ? [page.current.artist, page.current.album].filter(t => t).join(" — ")
                                   : qsTr("Adicione músicas ou vídeos à fila")
                color: Theme.textMuted
            }

            Slider {
                id: progress
                Layout.fillWidth: true
                from: 0
                to: Math.max(page.st.duration, 0.01)
                enabled: page.current !== null && page.st.state !== "stopped"
                value: pressed ? value : page.st.position
                onPressedChanged: if (!pressed) page.run("PLAYER SEEK " + value.toFixed(2))
            }
            RowLayout {
                Layout.fillWidth: true
                Label { text: page.fmt(progress.pressed ? progress.value : page.st.position); color: Theme.textMuted; font.family: Theme.mono }
                Item { Layout.fillWidth: true }
                Label { text: page.fmt(page.st.duration); color: Theme.textMuted; font.family: Theme.mono }
            }

            RowLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: 6
                ToolButton {
                    text: "🔀"
                    checkable: true
                    checked: page.st.shuffle
                    opacity: checked ? 1 : 0.45
                    ToolTip.visible: hovered; ToolTip.text: qsTr("Aleatório")
                    onClicked: page.run("PLAYER SHUFFLE " + (checked ? "on" : "off"))
                }
                ToolButton { text: "⏮"; font.pixelSize: 20; onClicked: page.run("PLAYER PREV") }
                RoundButton {
                    implicitWidth: 64
                    implicitHeight: 64
                    highlighted: true
                    font.pixelSize: 24
                    text: page.playing ? "⏸" : "▶"
                    onClicked: page.run(page.playing ? "PLAYER PAUSE" : "PLAYER PLAY")
                }
                ToolButton { text: "⏹"; font.pixelSize: 20; onClicked: page.run("PLAYER STOP") }
                ToolButton { text: "⏭"; font.pixelSize: 20; onClicked: page.run("PLAYER NEXT") }
                ToolButton {
                    text: page.st.repeat === "one" ? "🔂" : "🔁"
                    opacity: page.st.repeat === "off" ? 0.45 : 1
                    ToolTip.visible: hovered
                    ToolTip.text: page.st.repeat === "off" ? qsTr("Repetir: não") : page.st.repeat === "all" ? qsTr("Repetir: fila") : qsTr("Repetir: faixa")
                    onClicked: page.run("PLAYER REPEAT " + (page.st.repeat === "off" ? "all" : page.st.repeat === "all" ? "one" : "off"))
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Label { text: qsTr("Volume do player"); color: Theme.textMuted }
                Slider {
                    Layout.fillWidth: true
                    from: -40; to: 6; stepSize: 0.5
                    value: pressed ? value : page.st.volume
                    onMoved: page.run("PLAYER VOLUME " + value.toFixed(1))
                }
                Label { text: page.st.volume.toFixed(1) + " dB"; color: Theme.textMuted; font.family: Theme.mono }
            }

            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                font.pixelSize: 12
                color: Theme.textMuted
                text: page.routeIsPlayer
                      ? qsTr("Tocando pelas saídas da rota, com o EQ e os efeitos de cada uma. Funciona com esta janela fechada.")
                      : qsTr("Ao tocar, o player vira a fonte da rota (as mesmas saídas). Dá para voltar à fonte anterior depois.")
            }
            Button {
                visible: page.routeIsPlayer
                flat: true
                text: qsTr("Voltar para a fonte anterior")
                onClicked: page.run("PLAYER RELEASE")
            }
            Label {
                id: message
                visible: text.length > 0 || page.st.error.length > 0
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.warn
                text: page.st.error
            }
        }

        // ---- Queue
        Card {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredWidth: 1
            title: qsTr("Fila")
            subtitle: page.st.queue.length > 0
                      ? qsTr("%1 faixa(s) · duplo clique para tocar").arg(page.st.queue.length)
                      : qsTr("MP3, AAC/M4A, FLAC, ALAC, WAV, WMA e o áudio de vídeos MP4/MOV/WMV")
            headerItems: [
                Button { text: qsTr("Arquivos…"); onClicked: filesDialog.open() },
                Button { text: qsTr("Pasta…"); onClicked: folderDialog.open() },
                Button { text: qsTr("Limpar"); flat: true; enabled: page.st.queue.length > 0; onClicked: page.run("PLAYER CLEAR") }
            ]

            ListView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(200, page.height - 160)
                clip: true
                model: page.st.queue
                ScrollBar.vertical: ScrollBar {}
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    height: 46
                    radius: 8
                    color: index === page.st.index ? Theme.panelHover : (hover.hovered ? Theme.panelAlt : "transparent")
                    HoverHandler { id: hover }
                    TapHandler { onDoubleTapped: page.run("PLAYER PLAY " + index) }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 4
                        spacing: 10
                        Label {
                            text: index === page.st.index && page.playing ? "▶" : (index + 1)
                            color: index === page.st.index ? Theme.cyan : Theme.textDim
                            Layout.preferredWidth: 24
                            font.family: Theme.mono
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 0
                            Label { text: modelData.title; color: Theme.text; elide: Text.ElideRight; Layout.fillWidth: true }
                            Label { text: modelData.artist || " "; color: Theme.textMuted; font.pixelSize: 11; elide: Text.ElideRight; Layout.fillWidth: true }
                        }
                        Label { text: page.fmt(modelData.duration); color: Theme.textMuted; font.family: Theme.mono }
                        ToolButton {
                            text: "✕"
                            opacity: hover.hovered ? 0.8 : 0
                            onClicked: page.run("PLAYER REMOVE " + index)
                        }
                    }
                }
            }
        }
    }
}
