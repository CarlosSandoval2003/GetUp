import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import GetUp

// How each global audio input is mixed: recording tracks, balance, delay, monitoring and filters. Its device is in Settings, Audio.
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
                readonly property var info: root.studio.audio[modelData] || ({ label: modelData })
                Layout.fillWidth: true
                spacing: Theme.space1
                Text { text: info.label; color: Theme.textPrimary; font.pixelSize: Theme.fontBody; font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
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
                        Layout.preferredWidth: 90 * Theme.textScale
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
            text: "Monitoring plays on the device chosen in Settings, Audio (use headphones). Desktop audio cannot be monitored on its own device."
        }
    }
}
