import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import GetUp

// How the stream, the recording and the replays are encoded and where they are written, one tab each. Changes apply to the next one.
ColumnLayout {
    id: root
    property var studio: null
    property string tab: "streaming"
    readonly property var tabs: [{ key: "streaming", label: "Streaming" }, { key: "recording", label: "Recording" }, { key: "audio", label: "Audio" }, { key: "replay", label: "Replay buffer" }]
    readonly property var stream: studio ? studio.streamSettings : ({})
    readonly property var s: studio ? studio.recordingSettings : ({})
    readonly property var rec: studio ? studio.recording : ({ state: "idle", paths: [] })
    readonly property var plan: studio ? studio.streamPlan : ({ recordText: "", recordAudioKbps: 0 })
    readonly property bool asStream: s.quality === "stream"
    function set(key, v) { studio.setRecordingSetting(key, v) }
    function encoderChoices(list) { return (list || []).map(e => ({ label: e.label, value: e.id })) }
    spacing: Theme.space4

    component Bitrate: SettingsPage.Field { numeric: true; from: 100; to: 100000; stepSize: 500; label: "Video bitrate"; unit: "kbps" }
    component AudioBitrate: SettingsPage.Field { numeric: true; from: 32; to: 1024; stepSize: 32; label: "Audio bitrate"; unit: "kbps" }

    GSegments { model: root.tabs; current: root.tab; onPicked: (key) => root.tab = key }
    SettingsPage {
        id: streaming
        visible: root.tab === "streaming"
        studio: root.studio
        SettingsPage.Group {
            title: "Streaming settings"
            lock: streaming.streamLock
            SettingsPage.Entry {
                label: "Audio encoder"
                GCombo {
                    Layout.fillWidth: true
                    current: root.stream.audioEncoder !== undefined ? root.stream.audioEncoder : ""
                    model: root.encoderChoices(root.studio ? root.studio.audioEncoders : [])
                    spokenName: "Stream audio encoder"
                    onPicked: (v) => root.studio.setStreamSetting("audioEncoder", v)
                }
            }
            SettingsPage.Entry {
                label: "Video encoder"
                GCombo {
                    Layout.fillWidth: true
                    current: root.stream.videoEncoder !== undefined ? root.stream.videoEncoder : ""
                    model: root.encoderChoices(root.studio ? root.studio.videoEncoders : [])
                    spokenName: "Stream video encoder"
                    onPicked: (v) => root.studio.setStreamSetting("videoEncoder", v)
                }
            }
        }
        SettingsPage.Group {
            title: "Encoder settings"
            enabled: streaming.streamLock === ""
            Bitrate {
                value: root.stream.videoBitrate
                onCommitted: (v) => root.studio.setStreamSetting("videoBitrate", v)
            }
            SettingsPage.Note {
                objectName: "profileWarning"
                visible: !!root.stream.profileWarning
                color: Theme.warning
                text: root.stream.profileWarning !== undefined ? root.stream.profileWarning : ""
            }
        }
    }
    SettingsPage {
        id: recording
        objectName: "recordingPage"
        visible: root.tab === "recording"
        studio: root.studio
        SettingsPage.Group {
            title: "Recording settings"
            lock: recording.recordingLock
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space2
                SettingsPage.Field {
                    label: "Recording folder"
                    value: root.s.directory !== undefined ? root.s.directory : ""
                    onCommitted: (v) => root.set("directory", v)
                }
                GButton {
                    text: "Browse\u2026"
                    Accessible.name: "Browse for the recording folder"
                    onClicked: { folder.currentFolder = root.studio.recordingFolder(); folder.open() }
                }
            }
            SettingsPage.Entry {
                label: "Picture"
                also: "format orientation aspect ratio phone"
                GCombo {
                    objectName: "recordingPicture"
                    Layout.fillWidth: true
                    current: root.s.picture !== undefined ? root.s.picture : "horizontal"
                    model: [{ label: "Horizontal", value: "horizontal" }, { label: "Vertical", value: "vertical" }, { label: "Both, in two files", value: "both" }]
                    spokenName: "Picture of the recording"
                    onPicked: (v) => root.set("picture", v)
                }
            }
            SettingsPage.Note {
                objectName: "recordingPictureNote"
                readonly property bool missing: root.s.picture !== "horizontal" && root.studio !== null && !root.studio.vertical.on
                visible: root.s.picture !== "horizontal"
                color: missing ? Theme.warning : Theme.textTertiary
                text: missing ? "The vertical format is off, so " + (root.s.picture === "both" ? "only the horizontal picture is recorded." : "nothing can be recorded.") + " Turn it on under the preview."
                    : root.s.picture === "both" ? (root.asStream ? "They stop together. If you are streaming, each one starts at the next keyframe of its stream, so one can start up to 2 s after the other." : "They start and stop together.") + " The vertical file has \"vertical\" at the end of its name. Replays are horizontal."
                                                : "What you stream can be another one. The file has \"vertical\" at the end of its name. Replays are vertical too."
            }
            SettingsPage.Entry {
                label: "Recording format"
                GCombo {
                    Layout.fillWidth: true
                    current: root.s.container !== undefined ? root.s.container : "mkv"
                    model: root.studio ? root.studio.containers.map(c => ({ label: c.label, value: c.key })) : []
                    spokenName: "Recording format"
                    onPicked: (v) => root.set("container", v)
                }
            }
            SettingsPage.Note {
                visible: root.s.container === "mp4" || root.s.container === "mov"
                color: Theme.warning
                text: "If GetUp or the PC stops during the recording, this format can leave an unplayable file. MKV or Fragmented MP4 survive it."
            }
            SettingsPage.Entry {
                label: "Quality"
                GCombo {
                    objectName: "recordingQuality"
                    Layout.fillWidth: true
                    current: root.s.quality !== undefined ? root.s.quality : "own"
                    model: [{ label: "Same as the stream", value: "stream" }, { label: "Its own", value: "own" }]
                    spokenName: "Quality of the recording and the replays"
                    onPicked: (v) => root.set("quality", v)
                }
            }
            SettingsPage.Note {
                objectName: "recordingQualityNote"
                text: root.asStream ? root.plan.recordText + " Your computer encodes each picture once for the streams, the recording and the replays that use it, also when the stream starts later. A recording cannot be paused then, because the stream would freeze."
                                    : "Can be better than the stream and can be paused. Your computer encodes the picture once more for the recording, and again for the replay buffer."
            }
            SettingsPage.Entry {
                visible: !root.asStream
                label: "Video encoder"
                GCombo {
                    Layout.fillWidth: true
                    current: root.s.videoEncoder !== undefined ? root.s.videoEncoder : ""
                    model: root.encoderChoices(root.studio ? root.studio.videoEncoders : [])
                    spokenName: "Video encoder"
                    onPicked: (v) => root.set("videoEncoder", v)
                }
            }
            SettingsPage.Entry {
                visible: !root.asStream
                label: "Audio encoder"
                GCombo {
                    Layout.fillWidth: true
                    current: root.s.audioEncoder !== undefined ? root.s.audioEncoder : ""
                    model: root.encoderChoices(root.studio ? root.studio.audioEncoders : [])
                    spokenName: "Audio encoder"
                    onPicked: (v) => root.set("audioEncoder", v)
                }
            }
            SettingsPage.Entry {
                label: "Audio tracks"
                Repeater {
                    model: 6
                    delegate: GButton {
                        required property int index
                        readonly property bool single: root.studio ? root.studio.containers.some(c => c.key === root.s.container && !c.multiTrack) : false
                        readonly property bool on: root.s.tracks !== undefined && (root.s.tracks & (1 << index)) !== 0
                        Layout.fillWidth: true
                        compact: true
                        text: String(index + 1)
                        selected: on
                        Accessible.name: "Record audio track " + (index + 1) + ", " + (on ? "on" : "off")
                        onClicked: {
                            const next = single ? (1 << index) : (on ? root.s.tracks & ~(1 << index) : root.s.tracks | (1 << index))
                            if (next !== 0) root.set("tracks", next) // at least one track stays on
                        }
                    }
                }
            }
            SettingsPage.Note { text: "Each audio input chooses which tracks it feeds in the mixer. FLV carries one track." }
        }
        SettingsPage.Group {
            visible: !root.asStream
            title: "Encoder settings"
            enabled: recording.recordingLock === ""
            Bitrate {
                value: root.s.videoBitrate
                onCommitted: (v) => root.set("videoBitrate", v)
            }
        }
        SettingsPage.Note {
            visible: !!root.rec.path
            Layout.leftMargin: 0
            color: Theme.textSecondary
            text: (root.rec.state !== "idle" ? "Writing: " : root.rec.paths.length > 1 ? "Last files: " : "Last file: ") + root.rec.paths.join("\n")
        }
        SettingsPage.Note {
            visible: root.rec.state === "idle" && !!root.rec.error
            Layout.leftMargin: 0
            color: Theme.danger
            text: "Last recording ended with an error: " + root.rec.error
        }
    }
    SettingsPage {
        id: audio
        visible: root.tab === "audio"
        studio: root.studio
        SettingsPage.Group {
            title: "Stream"
            lock: audio.streamLock
            AudioBitrate {
                spokenName: "Stream audio bitrate (kbps)"
                value: root.stream.audioBitrate
                onCommitted: (v) => root.studio.setStreamSetting("audioBitrate", v)
            }
        }
        SettingsPage.Group {
            title: "Recording"
            lock: audio.recordingLock
            AudioBitrate {
                visible: !root.asStream
                spokenName: "Recording audio bitrate (kbps)"
                value: root.s.audioBitrate
                onCommitted: (v) => root.set("audioBitrate", v)
            }
            SettingsPage.Note { text: root.asStream ? "The one of the stream, " + root.plan.recordAudioKbps + " kbps for each recorded track. To change it, give the recording its own quality in Recording." : "For each recorded track. Replays use it too." }
        }
    }
    SettingsPage {
        id: replay
        visible: root.tab === "replay"
        studio: root.studio
        SettingsPage.Group {
            title: "Replay buffer"
            lock: replay.recordingLock
            SettingsPage.Field {
                numeric: true
                from: 1
                to: 1200
                stepSize: 5
                label: "Maximum replay time"
                unit: "s"
                value: root.s.replaySeconds
                onCommitted: (v) => root.set("replaySeconds", v)
            }
            SettingsPage.Note { text: "While it runs, the replay buffer takes up to " + root.s.replayMemoryMb + " MB of memory and " + (root.asStream ? "uses the encoding of the stream. " : "encodes the video once more, apart from the recording and the stream. ") + "A replay starts at a keyframe, so it can be about 2 s shorter than this. Replays use the folder, picture, format and encoders of the recording" + (root.s.picture === "both" ? ", and are horizontal when it has both." : ".") }
        }
    }
    FolderDialog {
        id: folder
        objectName: "folderDialog"
        title: "Choose the recording folder"
        onAccepted: root.set("directory", selectedFolder)
    }
}
