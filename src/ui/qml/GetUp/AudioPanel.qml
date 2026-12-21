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
                    Accessible.name: block.info.label + " device"
                    onPicked: (v) => root.studio.setAudioDevice(block.modelData, v)
                }
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    font.pixelSize: Theme.fontCaption
                    color: block.info.state === "missing" ? Theme.warning : Theme.textSecondary
                    text: block.info.state === "off" ? (block.modelData === "mic" ? "The microphone is off until you choose a device." : "Choose a device to capture it.")
                        : block.info.state === "missing" ? (block.devices.length === 0 ? "No audio device is available. Connect one; GetUp retries every 3 s."
                                                                                       : "That device is not connected. GetUp retries every 3 s, or choose another.")
                        : block.info.deviceId === "default" ? "Follows the Windows default device." : "Capturing the selected device."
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
            }
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textTertiary
            font.pixelSize: Theme.fontCaption
            text: "Desktop audio is what the PC plays (loopback). Do not hear your own microphone through speakers while recording both: it will be captured twice."
        }
    }
}
