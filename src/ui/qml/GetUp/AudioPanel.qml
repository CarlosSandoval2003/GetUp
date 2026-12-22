import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import GetUp

// Device choice of each global audio input. The list comes from the WASAPI module at the moment of asking
// (Refresh asks again). A saved device that is not connected stays selected and is reported, never replaced:
// the module itself retries every 3 s, and "Reopen device" forces an immediate retry.
Flickable {
    id: root
    property var studio: null
    clip: true
    contentWidth: width
    contentHeight: col.implicitHeight
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    ColumnLayout {
        id: col
        width: root.width - Theme.space3
        spacing: Theme.space3
        Text { text: "Monitoring device"; color: Theme.textSecondary; font.pixelSize: Theme.fontCaption }
        GCombo {
            id: monitorCombo
            Layout.fillWidth: true
            Accessible.name: "Monitoring device"
            model: root.studio && root.visible ? root.studio.monitorDevices() : []
            current: root.studio ? root.studio.monitorDevice : "default"
            onPicked: (v) => root.studio.setMonitorDevice(v)
        }
        Text { text: "Recording tracks"; color: Theme.textSecondary; font.pixelSize: Theme.fontCaption }
        RowLayout {
            spacing: Theme.space1
            GButton { text: "One mix"; Accessible.description: "Every input on track 1; record track 1"; onClicked: root.studio.applyTrackPreset("mix") }
            GButton { text: "Mix + separate"; Accessible.description: "Track 1 has the mix; desktop, microphone and program also get tracks 2, 3 and 4"; onClicked: root.studio.applyTrackPreset("isolated") }
        }
        Text { // duplicate guidance: the chosen program is also part of the desktop loopback
            readonly property var d: root.studio ? root.studio.audio.desktop : undefined
            readonly property var a: root.studio ? root.studio.audio.app : undefined
            function heard(s) { return s !== undefined && s.state !== "off" && !s.muted && s.volumeDb > -60 && s.monitor !== "only" }
            visible: heard(d) && heard(a) && (d.tracks & a.tracks) !== 0
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.warning
            font.pixelSize: Theme.fontCaption
            text: "App Audio and Desktop Audio share a track, so that program is recorded twice. Mute one, or give them different tracks."
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        Repeater {
            model: root.studio ? root.studio.audioKeys : []
            delegate: ColumnLayout {
                id: block
                required property string modelData
                readonly property var info: root.studio.audio[modelData] || ({ label: modelData, state: "off", deviceId: "" })
                property var devices: []
                function refresh() { devices = root.studio.audioDevices(modelData) }
                function choices() {
                    const out = [{ label: "Off (capture nothing)", value: "", disabled: false }]
                    for (const d of devices) out.push({ label: d.label, value: d.value, disabled: false })
                    // A saved device that is gone stays in the list so the choice is visible and not silently replaced.
                    if (info.deviceId !== "" && !devices.some(d => d.value === info.deviceId))
                        out.push({ label: "Saved device (not connected)", value: info.deviceId, disabled: false })
                    return out
                }
                Component.onCompleted: refresh()
                Layout.fillWidth: true
                spacing: Theme.space1
                Text { text: info.label; color: Theme.textPrimary; font.pixelSize: Theme.fontBody; font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
                GCombo {
                    Layout.fillWidth: true
                    current: block.info.deviceId
                    model: block.choices()
                    Accessible.name: block.info.label + (block.modelData === "app" ? " program" : " device")
                    onPicked: (v) => root.studio.setAudioDevice(block.modelData, v)
                }
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    font.pixelSize: Theme.fontCaption
                    color: block.info.state === "missing" ? Theme.warning : Theme.textSecondary
                    text: block.info.state === "off" ? (block.modelData === "mic" ? "The microphone is off until you choose a device." : block.modelData === "app" ? "Choose a running program to capture only its sound. Desktop audio also carries it: mute one to avoid hearing it twice." : "Choose a device to capture it.")
                        : block.info.state === "missing" && block.modelData === "app" ? "That application has no open window. GetUp keeps looking for it."
                        : block.info.state === "missing" ? (block.devices.length === 0 ? "No audio device is available. Connect one; GetUp retries every 3 s."
                                                                                       : "That device is not connected. GetUp retries every 3 s, or choose another.")
                        : block.info.deviceId === "default" ? "Follows the Windows default device." : block.modelData === "app" ? "Capturing only this program." : "Capturing the selected device."
                    Accessible.name: text
                }
                RowLayout {
                    spacing: Theme.space1
                    GButton { text: "Refresh list"; onClicked: block.refresh() }
                    GButton {
                        text: "Reopen device"
                        enabled: block.info.state !== "off"
                        onClicked: root.studio.restartAudio(block.modelData)
                    }
                }
                RowLayout {
                    spacing: Theme.space2
                    GField {
                        Layout.fillWidth: true
                        label: "Balance (-100 left, 100 right)"
                        numeric: true; from: -100; to: 100; stepSize: 5
                        value: block.info.balance || 0
                        onCommitted: (v) => root.studio.setAudioBalance(block.modelData, v)
                    }
                    GField {
                        Layout.preferredWidth: 90
                        label: "Delay"; unit: "ms"
                        numeric: true; from: -950; to: 20000; stepSize: 10
                        value: block.info.syncMs || 0
                        onCommitted: (v) => root.studio.setAudioSync(block.modelData, v)
                    }
                }
                Text { text: "Monitoring"; color: Theme.textSecondary; font.pixelSize: Theme.fontCaption }
                GCombo {
                    Layout.fillWidth: true
                    Accessible.name: block.info.label + " monitoring"
                    model: [{ label: "Off", value: "off" }, { label: "Monitor only (not recorded)", value: "only" }, { label: "Monitor and record", value: "both" }]
                    current: block.info.monitor || "off"
                    onPicked: (v) => root.studio.setAudioMonitor(block.modelData, v)
                }
                GButton {
                    property bool open: false
                    id: filtersToggle
                    text: (open ? "Hide filters" : "Filters") + (strip.filterList.length > 0 ? " (" + strip.filterList.length + ")" : "")
                    selected: open
                    Accessible.name: block.info.label + " filters"
                    onClicked: open = !open
                }
                FilterList {
                    id: strip
                    visible: filtersToggle.open
                    Layout.fillWidth: true
                    studio: root.studio
                    ownerId: "audio:" + block.modelData
                    emptyText: "No filters. They apply to this input, from the top down."
                }
            }
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textTertiary
            font.pixelSize: Theme.fontCaption
            text: "Desktop audio is what the PC plays (loopback). Do not hear your own microphone through speakers while recording both: it will be captured twice. Monitoring plays on the default output (use headphones); desktop audio cannot be monitored on its own device."
        }
    }
}
