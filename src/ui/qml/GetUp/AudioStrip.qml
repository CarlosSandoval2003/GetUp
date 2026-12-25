import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import GetUp

// One global audio input: name and device state, level meter, dB fader with exact entry, mute.
// Device choice lives in Settings, Audio (DevicesPanel); here a strip that captures nothing says so and links there.
Item {
    id: root
    property var studio: null
    property string key: ""
    signal chooseDevice()
    readonly property var info: studio && studio.audio[key] ? studio.audio[key] : ({ label: key, state: "off", muted: false, volumeDb: 0, deviceId: "" })
    readonly property var lv: studio && studio.audioLevels[key] ? studio.audioLevels[key] : null
    readonly property bool off: info.state === "off"
    readonly property real minDb: -60
    function dbText(v) { return v <= minDb ? "-inf" : v.toFixed(1) }
    function setDb(v) { studio.setAudioVolume(key, v) }

    implicitHeight: col.implicitHeight
    onLvChanged: { if (lv) meter.feed(lv.peakL, lv.peakR, lv.magL, lv.magR); else meter.clear() }

    ColumnLayout {
        id: col
        width: parent.width
        spacing: Theme.space1

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space2
            Text {
                text: root.info.label
                color: Theme.textPrimary
                font.pixelSize: Theme.fontBody
                font.weight: Font.DemiBold
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
            Text {
                Layout.fillWidth: true
                elide: Text.ElideRight
                font.pixelSize: Theme.fontCaption
                color: root.info.state === "missing" ? Theme.warning : Theme.textSecondary
                text: root.off ? "Off, nothing is captured"
                    : root.info.state === "missing" ? "Device not found, retrying every 3 s"
                    : root.info.muted ? "Muted"
                    : root.info.deviceId === "default" ? "Default device" : "Selected device"
                Accessible.role: Accessible.StaticText
                Accessible.name: root.info.label + ": " + text
            }
            Text { // numeric peak: the meter's color is never the only cue
                visible: !root.off
                text: meter.heldPeak <= -99 ? "-inf" : meter.heldPeak.toFixed(1) + " dB"
                color: meter.heldPeak > -6 ? Theme.danger : Theme.textSecondary
                font.pixelSize: Theme.fontCaption
                font.features: { "tnum": 1 }
                Accessible.ignored: true
            }
            GButton {
                visible: root.off
                text: root.info.label === "App Audio" ? "Choose program" : "Choose device"
                implicitHeight: Theme.stripHeight
                Accessible.name: "Choose a device for " + root.info.label
                onClicked: root.chooseDevice()
            }
            GButton {
                visible: !root.off
                text: root.info.muted ? "Unmute" : "Mute"
                implicitHeight: Theme.stripHeight
                selected: root.info.muted
                Accessible.name: (root.info.muted ? "Unmute " : "Mute ") + root.info.label
                onClicked: root.studio.setAudioMuted(root.key, !root.info.muted)
            }
        }
        RowLayout { // which recording tracks this input is mixed into
            Layout.fillWidth: true
            spacing: Theme.space1
            Text { text: "Tracks"; color: Theme.textSecondary; font.pixelSize: Theme.fontCaption; Layout.rightMargin: Theme.space1 }
            GGroup {
                implicitHeight: Theme.stripHeight
                Repeater {
                    model: 6
                    delegate: GButton {
                        required property int index
                        readonly property int mask: root.info.tracks !== undefined ? root.info.tracks : 1
                        readonly property bool on: (mask & (1 << index)) !== 0
                        flat: true
                        pill: true
                        implicitHeight: Theme.stripHeight - 4
                        implicitWidth: 32 * Theme.textScale
                        text: String(index + 1)
                        selected: on
                        Accessible.name: root.info.label + " in track " + (index + 1) + ", " + (on ? "on" : "off")
                        onClicked: { const next = on ? mask & ~(1 << index) : mask | (1 << index); if (next !== 0) root.studio.setAudioTracks(root.key, next) }
                    }
                }
            }
        }
        AudioMeter {
            id: meter
            Layout.fillWidth: true
            active: !root.off
            muted: root.info.muted
            label: root.info.label
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space2
            Slider {
                id: fader
                Layout.fillWidth: true
                implicitHeight: 24
                from: root.minDb
                to: 12
                stepSize: 0.5
                value: root.info.volumeDb
                enabled: !root.off
                onMoved: root.setDb(value)
                Keys.onPressed: (e) => { if (e.key === Qt.Key_Home) { root.setDb(0); e.accepted = true } }
                Accessible.name: root.info.label + " volume"
                Accessible.description: root.dbText(value) + " dB. Home resets to 0 dB."
                background: Rectangle {
                    x: fader.leftPadding
                    y: fader.topPadding + fader.availableHeight / 2 - height / 2
                    width: fader.availableWidth
                    height: 6
                    radius: 3
                    color: Theme.highContrast ? Theme.borderSubtle : Theme.track
                    Rectangle { // unity gain mark: 0 dB
                        x: parent.width * (0 - fader.from) / (fader.to - fader.from)
                        y: -3
                        width: 1
                        height: 12
                        color: Theme.textTertiary
                    }
                    Rectangle { width: fader.visualPosition * parent.width; height: parent.height; radius: 3; color: Theme.mainA; opacity: fader.enabled ? 1 : 0.4 }
                }
                handle: GFace {
                    x: fader.leftPadding + fader.visualPosition * (fader.availableWidth - width)
                    y: fader.topPadding + fader.availableHeight / 2 - height / 2
                    implicitWidth: 26
                    implicitHeight: 18
                    radius: height / 2
                    fillA: fader.enabled || !Theme.dark ? Theme.knob : Theme.switchOff
                    sheen: 0
                    rim: fader.visualFocus ? Theme.accent : "transparent"
                    line: 2
                    even: 1
                    bleed: Theme.lift
                    scale: fader.pressed && !Theme.still ? 1.12 : 1
                    Behavior on scale { NumberAnimation { duration: Theme.motionPress; easing.type: Easing.OutCubic } }
                }
            }
            TextField {
                id: entry
                Layout.preferredWidth: 64 * Theme.textScale
                implicitHeight: Theme.stripHeight + 4
                enabled: !root.off
                horizontalAlignment: TextInput.AlignRight
                text: root.dbText(root.info.volumeDb)
                color: Theme.textPrimary
                selectionColor: Theme.accent
                selectedTextColor: Theme.accentOn
                font.pixelSize: Theme.fontControl
                font.features: { "tnum": 1 }
                selectByMouse: true
                leftPadding: Theme.space2
                rightPadding: Theme.space2
                function revert() { text = Qt.binding(() => root.dbText(root.info.volumeDb)) }
                onEditingFinished: {
                    const t = text.trim().toLowerCase().replace(",", ".")
                    const n = (t === "-inf" || t === "-\u221E") ? root.minDb : Number(t)
                    if (t !== "" && isFinite(n)) root.setDb(Math.max(root.minDb, Math.min(12, n)))
                    revert() // show what the engine accepted
                }
                Keys.onEscapePressed: { revert(); focus = false }
                background: GField.Well { focused: entry.activeFocus; opacity: entry.enabled ? 1 : 0.5 }
                Accessible.role: Accessible.EditableText
                Accessible.name: root.info.label + " volume in dB"
            }
            Text { text: "dB"; color: Theme.textSecondary; font.pixelSize: Theme.fontCaption }
        }
    }
}
