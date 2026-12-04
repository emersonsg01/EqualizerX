import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import EqualizerX

ApplicationWindow {
    id: window

    property int initialPage: 0
    property bool startMini: false
    property bool startHidden: false   // --background: tray only

    // Device whose chain the Equalizer / Effects pages edit (device id).
    property string selectedDevice: ""

    readonly property var renderDevices: service.devices.filter(d => d.direction === "render")
    readonly property var captureDevices: service.devices.filter(d => d.direction === "capture")
    readonly property var selectedDeviceInfo: service.devices.find(d => d.id === selectedDevice)

    readonly property var pages: [
        { title: qsTr("Painel"), glyph: "◈" },
        { title: qsTr("Dispositivos"), glyph: "▤" },
        { title: qsTr("Roteamento"), glyph: "⇶" },
        { title: qsTr("Mixer"), glyph: "☰" },
        { title: qsTr("Equalizador"), glyph: "≋" },
        { title: qsTr("Efeitos"), glyph: "✦" },
        { title: qsTr("Espacial"), glyph: "◎" },
        { title: qsTr("Plugins"), glyph: "⧉" },
        { title: qsTr("Visualizador"), glyph: "∿" },
        { title: qsTr("Presets"), glyph: "★" },
        { title: qsTr("Tesseract Player"), glyph: "▶" },
        { title: qsTr("Diagnóstico"), glyph: "⌁" },
        { title: qsTr("Configurações"), glyph: "⚙" }
    ]

    width: 1320
    height: 820
    minimumWidth: 1000
    minimumHeight: 640
    visible: !startHidden
    title: "Tesseract Equalizer"
    color: Theme.bg

    Material.theme: Material.Dark
    Material.accent: Theme.cyan
    Material.primary: Theme.electric
    Material.background: Theme.panel
    Material.foreground: Theme.text

    ServiceClient { id: service }

    // Pick the default output once devices are known; load its parameters.
    Connections {
        target: service
        function onDevicesChanged() {
            if (window.selectedDevice === "" || !window.selectedDeviceInfo) {
                const def = window.renderDevices.find(d => d.default) || window.renderDevices[0]
                if (def)
                    window.selectedDevice = def.id
            }
        }
        function onConnectedChanged() {
            if (service.connected && window.selectedDevice !== "")
                service.loadParams(window.selectedDevice)
        }
    }
    onSelectedDeviceChanged: if (selectedDevice !== "") service.loadParams(selectedDevice)

    // Closing the window keeps Tesseract Equalizer in the tray; audio is never interrupted.
    onClosing: (close) => {
        if (App.trayAvailable) {
            close.accepted = false
            window.hide()
            if (!hiddenNoticeShown) {
                hiddenNoticeShown = true
                App.notify("Tesseract Equalizer", qsTr("Continua rodando na bandeja. O áudio não foi interrompido."))
            }
        }
    }
    property bool hiddenNoticeShown: false

    Connections {
        target: App
        function onShowRequested() { window.show(); window.raise(); window.requestActivate() }
        function onMiniRequested() { mini.visible = !mini.visible }
        function onQuitRequested(stopService) {
            if (stopService)
                service.shutdownService()
            Qt.callLater(Qt.quit)
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Sidebar {
            Layout.fillHeight: true
            service: service
            pages: window.pages
            currentIndex: stack.currentIndex
            onNavigate: (index) => stack.currentIndex = index
            onToggleMini: mini.visible = !mini.visible
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            // Header: page title + device being edited
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 68
                color: "transparent"

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 28
                    anchors.rightMargin: 24
                    spacing: 14

                    Label {
                        text: window.pages[stack.currentIndex].title
                        color: Theme.text
                        font.pixelSize: 24
                        font.weight: Font.DemiBold
                    }
                    Item { Layout.fillWidth: true }

                    Label {
                        visible: stack.currentIndex >= 4 && stack.currentIndex <= 9 // pages that edit one device
                        text: qsTr("Editando")
                        color: Theme.textMuted
                        font.pixelSize: 12
                    }
                    ComboBox {
                        visible: stack.currentIndex >= 4 && stack.currentIndex <= 9 // pages that edit one device
                        Layout.preferredWidth: 340
                        model: window.renderDevices
                        textRole: "name"
                        valueRole: "id"
                        currentIndex: window.renderDevices.findIndex(d => d.id === window.selectedDevice)
                        onActivated: window.selectedDevice = currentValue
                    }

                    Rectangle {
                        implicitWidth: routeChip.implicitWidth + 24
                        implicitHeight: 30
                        radius: 15
                        color: service.routeActive ? Qt.rgba(0.13, 0.83, 0.93, 0.12) : Theme.panel
                        border.color: service.routeActive ? Theme.cyan : Theme.border
                        Label {
                            id: routeChip
                            anchors.centerIn: parent
                            text: service.routeActive ? "● " + qsTr("Rota ativa") + " · " + service.route.outputs.length + qsTr(" saída(s)")
                                                      : "○ " + qsTr("Sem rota")
                            color: service.routeActive ? Theme.cyan : Theme.textMuted
                            font.pixelSize: 12
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: stack.currentIndex = 2
                        }
                    }
                }
            }

            StackLayout {
                id: stack
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: Math.max(0, Math.min(window.initialPage, window.pages.length - 1))

                DashboardPage {
                    service: service
                    onOpenPage: (index) => stack.currentIndex = index
                }
                DevicesPage {
                    service: service
                    selectedDevice: window.selectedDevice
                    onEditDevice: (id) => { window.selectedDevice = id; stack.currentIndex = 4 }
                }
                RoutingPage {
                    service: service
                    renderDevices: window.renderDevices
                    captureDevices: window.captureDevices
                }
                MixerPage { service: service }
                EqualizerPage {
                    service: service
                    device: window.selectedDevice
                }
                EffectsPage {
                    service: service
                    device: window.selectedDevice
                }
                SpatialPage {
                    service: service
                    device: window.selectedDevice
                }
                PluginsPage {
                    service: service
                    device: window.selectedDevice
                }
                VisualizerPage {
                    service: service
                    device: window.selectedDevice
                    deviceName: window.selectedDeviceInfo ? window.selectedDeviceInfo.name : ""
                }
                PresetsPage {
                    service: service
                    device: window.selectedDevice
                    deviceName: window.selectedDeviceInfo ? window.selectedDeviceInfo.name : ""
                }
                PlayerPage { service: service }
                DiagnosticsPage { service: service }
                SettingsPage { service: service }
            }
        }
    }

    MiniWindow {
        id: mini
        objectName: "miniWindow"
        service: service
        device: window.selectedDevice
        deviceName: window.selectedDeviceInfo ? window.selectedDeviceInfo.name : ""
        visible: window.startMini
        onOpenMain: { window.show(); window.raise(); window.requestActivate() }
    }

    SplashOverlay { anchors.fill: parent; visible: !window.startHidden }
}
