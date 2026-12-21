import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import GetUp

// Streaming settings. Changes apply to the next stream; they are locked while one runs. The stream key is
// write-only: the panel only knows whether one is set. It is stored encrypted for this Windows user (outside the profile file).
Flickable {
    id: root
    property var studio: null
    readonly property var s: studio ? studio.streamSettings : ({})
    readonly property var st: studio ? studio.streaming : ({ state: "idle", error: "" })
    readonly property bool busy: st.state !== "idle"
    function set(key, v) { studio.setStreamSetting(key, v) }
    function encoderChoices(list) { return (list || []).map(e => ({ label: e.label, value: e.id, disabled: false })) }
    function serviceChoices() {
        const out = [{ label: "Custom server", value: "", disabled: false }]
        for (const n of (studio ? studio.streamServices : [])) out.push({ label: n, value: n, disabled: false })
        return out
    }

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
            text: "Streaming: stop the stream to change these settings."
        }
        Text { text: "Service"; color: Theme.textSecondary; font.pixelSize: Theme.fontCaption }
        GCombo {
            Layout.fillWidth: true
            enabled: !root.busy
            current: root.s.service !== undefined ? root.s.service : ""
            model: root.serviceChoices()
            Accessible.name: "Service"
            onPicked: (v) => root.set("service", v)
        }
        GField {
            visible: !root.s.service
            Layout.fillWidth: true
            enabled: !root.busy
            label: "Server address"
            value: root.s.server !== undefined ? root.s.server : ""
            onCommitted: (v) => root.set("server", v)
        }
        Text {
            visible: !!root.s.service
            text: "Server"
            color: Theme.textSecondary
            font.pixelSize: Theme.fontCaption
        }
        GCombo {
            visible: !!root.s.service
            Layout.fillWidth: true
            enabled: !root.busy
            current: root.s.server !== undefined ? root.s.server : ""
            model: (root.studio ? root.studio.streamServers : []).map(o => ({ label: o.label, value: o.value, disabled: false }))
            Accessible.name: "Server"
            onPicked: (v) => root.set("server", v)
        }
        Text {
            visible: !!root.s.warning
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.warning
            font.pixelSize: Theme.fontCaption
            text: root.s.warning !== undefined ? root.s.warning : ""
            Accessible.name: text
        }
        GField {
            Layout.fillWidth: true
            enabled: !root.busy
            secret: true
            label: root.s.hasKey ? "Stream key (set: type to replace)" : "Stream key"
            value: ""
            onCommitted: (v) => root.set("key", v)
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space2
            Text {
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.textTertiary
                font.pixelSize: Theme.fontCaption
                text: root.s.hasKey ? "A key is saved with this profile, encrypted for your Windows user. It is never shown or exported."
                                    : "Paste the key from your streaming service. It is saved encrypted for your Windows user."
            }
            GButton {
                visible: !!root.s.hasKey
                enabled: !root.busy
                text: "Clear key"
                onClicked: root.set("key", "")
            }
        }
        Text { text: "Video encoder"; color: Theme.textSecondary; font.pixelSize: Theme.fontCaption }
        GCombo {
            Layout.fillWidth: true
            enabled: !root.busy
            current: root.s.videoEncoder !== undefined ? root.s.videoEncoder : ""
            model: root.encoderChoices(root.studio ? root.studio.videoEncoders : [])
            Accessible.name: "Stream video encoder"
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
            Accessible.name: "Stream audio encoder"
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
            numeric: true
            from: 0
            to: 900
            label: "Stream delay"
            unit: "s"
            value: root.s.delay
            onCommitted: (v) => root.set("delay", v)
        }
        GField {
            Layout.fillWidth: true
            enabled: !root.busy
            numeric: true
            from: 0
            to: 100
            label: "Reconnect attempts"
            value: root.s.retries
            onCommitted: (v) => root.set("retries", v)
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textTertiary
            font.pixelSize: Theme.fontCaption
            text: "Go live sends your video and audio to the server above. The delay holds the stream back; stopping waits for it to empty."
        }
        Text {
            visible: !root.busy && root.st.error !== undefined && root.st.error !== ""
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.danger
            font.pixelSize: Theme.fontCaption
            text: "Last stream ended with an error: " + root.st.error
            Accessible.name: text
        }
    }
}
