import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import GetUp

// Recording settings. Changes apply to the next recording; they are locked while one runs (the running
// output keeps the settings it started with, so editing them would only mislead).
Flickable {
    id: root
    property var studio: null
    readonly property var s: studio ? studio.recordingSettings : ({})
    readonly property var rec: studio ? studio.recording : ({ state: "idle" })
    readonly property bool busy: rec.state !== "idle"
    function set(key, v) { studio.setRecordingSetting(key, v) }
    function encoderChoices(list) { return (list || []).map(e => ({ label: e.label, value: e.id, disabled: false })) }

    clip: true
    contentWidth: width
    contentHeight: col.implicitHeight
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    ColumnLayout {
        id: col
        width: root.width - Theme.space3
        spacing: Theme.space2

        Text {
            visible: root.busy
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.warning
            font.pixelSize: Theme.fontCaption
            text: "Recording in progress: stop it to change these settings."
        }
        GField {
            Layout.fillWidth: true
            enabled: !root.busy
            label: "Folder"
            value: root.s.directory !== undefined ? root.s.directory : ""
            onCommitted: (v) => root.set("directory", v)
        }
        Text { text: "Format"; color: Theme.textSecondary; font.pixelSize: Theme.fontCaption }
        GCombo {
            Layout.fillWidth: true
            enabled: !root.busy
            current: root.s.container !== undefined ? root.s.container : "mkv"
            model: [ { label: "MKV (safest)", value: "mkv", disabled: false },
                     { label: "MP4", value: "mp4", disabled: false },
                     { label: "MOV", value: "mov", disabled: false } ]
            Accessible.name: "Format"
            onPicked: (v) => root.set("container", v)
        }
        Text {
            visible: root.s.container === "mp4" || root.s.container === "mov"
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.warning
            font.pixelSize: Theme.fontCaption
            text: "If GetUp or the PC stops during the recording, this format can leave an unplayable file. MKV survives it."
        }
        Text { text: "Video encoder"; color: Theme.textSecondary; font.pixelSize: Theme.fontCaption }
        GCombo {
            Layout.fillWidth: true
            enabled: !root.busy
            current: root.s.videoEncoder !== undefined ? root.s.videoEncoder : ""
            model: root.encoderChoices(root.studio ? root.studio.videoEncoders : [])
            Accessible.name: "Video encoder"
            onPicked: (v) => root.set("videoEncoder", v)
        }
        GField {
            Layout.fillWidth: true
            enabled: !root.busy
            numeric: true
            from: 100
            to: 100000
            stepSize: 500
            label: "Video bitrate"
            unit: "kbps"
            value: root.s.videoBitrate
            onCommitted: (v) => root.set("videoBitrate", v)
        }
        Text { text: "Audio encoder"; color: Theme.textSecondary; font.pixelSize: Theme.fontCaption }
        GCombo {
            Layout.fillWidth: true
            enabled: !root.busy
            current: root.s.audioEncoder !== undefined ? root.s.audioEncoder : ""
            model: root.encoderChoices(root.studio ? root.studio.audioEncoders : [])
            Accessible.name: "Audio encoder"
            onPicked: (v) => root.set("audioEncoder", v)
        }
        GField {
            Layout.fillWidth: true
            enabled: !root.busy
            numeric: true
            from: 32
            to: 1024
            stepSize: 32
            label: "Audio bitrate"
            unit: "kbps"
            value: root.s.audioBitrate
            onCommitted: (v) => root.set("audioBitrate", v)
        }
        GField {
            Layout.fillWidth: true
            enabled: !root.busy
            label: "File name format"
            value: root.s.filenameFormat !== undefined ? root.s.filenameFormat : ""
            onCommitted: (v) => root.set("filenameFormat", v)
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textTertiary
            font.pixelSize: Theme.fontCaption
            text: "Tokens: %CCYY year, %MM month, %DD day, %hh hour, %mm minute, %ss second. An existing file is never overwritten."
        }
        Text {
            visible: root.rec.path !== undefined && root.rec.path !== ""
            Layout.fillWidth: true
            wrapMode: Text.WrapAnywhere
            color: Theme.textSecondary
            font.pixelSize: Theme.fontCaption
            text: (root.busy ? "Writing: " : "Last file: ") + root.rec.path
            Accessible.name: text
        }
        Text {
            visible: !root.busy && root.rec.error !== undefined && root.rec.error !== ""
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.danger
            font.pixelSize: Theme.fontCaption
            text: "Last recording ended with an error: " + root.rec.error
            Accessible.name: text
        }
    }
}
