import QtQuick
import QtQuick.Layouts
import GetUp

// Device of each global audio input. The list comes from the WASAPI module at the moment of asking (Refresh asks again).
// A saved device that is not connected stays selected and is reported, never replaced: the module itself retries every 3 s,
// and "Reopen device" forces an immediate retry.
SettingsPage {
    id: root
    SettingsPage.Group {
        title: "Global audio devices"
        Repeater {
            model: root.studio ? root.studio.audioKeys : []
            delegate: ColumnLayout {
                id: block
                required property string modelData
                readonly property var info: root.studio.audio[modelData] || ({ label: modelData, state: "off", deviceId: "" })
                property var devices: []
                function refresh() { devices = root.studio.audioDevices(modelData) }
                function choices() {
                    const out = [{ label: "Off (capture nothing)", value: "" }].concat(devices)
                    // A saved device that is gone stays in the list so the choice is visible and not silently replaced.
                    if (info.deviceId !== "" && !devices.some(d => d.value === info.deviceId))
                        out.push({ label: "Saved device (not connected)", value: info.deviceId })
                    return out
                }
                Component.onCompleted: refresh()
                Layout.fillWidth: true
                Layout.bottomMargin: Theme.space3
                spacing: Theme.space1
                SettingsPage.Entry {
                    label: block.info.label
                    also: block.modelData === "mic" ? "microphone sound input" : block.modelData === "desktop" ? "computer sound speakers" : "program sound"
                    GCombo {
                        Layout.fillWidth: true
                        current: block.info.deviceId
                        model: block.choices()
                        Accessible.name: block.info.label + (block.modelData === "app" ? " program" : " device")
                        onPicked: (v) => root.studio.setAudioDevice(block.modelData, v)
                    }
                }
                SettingsPage.Note {
                    color: block.info.state === "missing" ? Theme.warning : Theme.textSecondary
                    text: block.info.state === "off" ? (block.modelData === "mic" ? "The microphone is off until you choose a device." : block.modelData === "app" ? "Choose a running program to capture only its sound. Desktop audio also carries it: mute one to avoid hearing it twice." : "Choose a device to capture it.")
                        : block.info.state === "missing" && block.modelData === "app" ? "That application has no open window. GetUp keeps looking for it."
                        : block.info.state === "missing" ? (block.devices.length === 0 ? "No audio device is available. Connect one; GetUp retries every 3 s."
                                                                                       : "That device is not connected. GetUp retries every 3 s, or choose another.")
                        : block.info.deviceId === "default" ? "Follows the Windows default device." : block.modelData === "app" ? "Capturing only this program." : "Capturing the selected device."
                }
                SettingsPage.Entry {
                    GButton { compact: true; text: "Refresh list"; Accessible.name: "Refresh the list for " + block.info.label; onClicked: block.refresh() }
                    GButton {
                        compact: true
                        text: "Reopen device"
                        Accessible.name: "Reopen the device of " + block.info.label
                        enabled: block.info.state !== "off"
                        onClicked: root.studio.restartAudio(block.modelData)
                    }
                    Item { Layout.fillWidth: true }
                }
            }
        }
        SettingsPage.Note { text: "Desktop audio is what the PC plays. Do not play your own microphone through speakers while recording both: it will be captured twice." }
    }
    SettingsPage.Group {
        title: "Advanced"
        SettingsPage.Entry {
            label: "Monitoring device"
            GCombo {
                Layout.fillWidth: true
                Accessible.name: "Monitoring device"
                model: root.studio && root.visible ? root.studio.monitorDevices() : []
                current: root.studio ? root.studio.monitorDevice : "default"
                onPicked: (v) => root.studio.setMonitorDevice(v)
            }
        }
        SettingsPage.Note { text: "Where you hear the inputs you monitor. Choose which ones in the Audio tab of the main window." }
    }
}
