import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Canvas size and frame rate of the active profile. Applied at once; refused while recording or streaming.
// Scenes are rescaled with the canvas height by the engine, so a layout keeps its proportions.
ColumnLayout {
    id: root
    property var studio: null
    readonly property var v: studio ? studio.videoSettings : ({ width: 0, height: 0, fps: "" })
    readonly property bool busy: studio ? (studio.recording.state !== "idle" || studio.streaming.state !== "idle") : false
    readonly property var presets: [
        { label: "1920x1080", value: "1920x1080" }, { label: "1280x720", value: "1280x720" },
        { label: "2560x1440", value: "2560x1440" }, { label: "3840x2160", value: "3840x2160" },
        { label: "Vertical 1080x1920", value: "1080x1920" } ]
    spacing: Theme.space2

    Text {
        visible: root.busy
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.warning
        font.pixelSize: Theme.fontCaption
        text: "Stop the recording and the stream to change the video settings."
    }
    Text { text: "Canvas preset"; color: Theme.textSecondary; font.pixelSize: Theme.fontCaption }
    GCombo {
        Layout.fillWidth: true
        enabled: !root.busy
        Accessible.name: "Canvas preset"
        model: root.presets
        current: root.v.width + "x" + root.v.height
        onPicked: (val) => root.studio.setVideoSetting("size", val)
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.space2
        GField {
            Layout.fillWidth: true
            enabled: !root.busy
            label: "Width"; unit: "px"; numeric: true; from: 320; to: 7680
            value: root.v.width
            onCommitted: (n) => root.studio.setVideoSetting("width", n)
        }
        GField {
            Layout.fillWidth: true
            enabled: !root.busy
            label: "Height"; unit: "px"; numeric: true; from: 240; to: 4320
            value: root.v.height
            onCommitted: (n) => root.studio.setVideoSetting("height", n)
        }
    }
    Text { text: "Frame rate"; color: Theme.textSecondary; font.pixelSize: Theme.fontCaption }
    GCombo {
        Layout.fillWidth: true
        enabled: !root.busy
        Accessible.name: "Frame rate"
        model: root.studio ? root.studio.videoFpsChoices : []
        current: root.v.fps
        onPicked: (val) => root.studio.setVideoSetting("fps", val)
    }
    Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.textTertiary
        font.pixelSize: Theme.fontCaption
        text: "Recording and streaming use this size. Sizes must be even. Scenes are rescaled in proportion to the canvas height; changing the aspect ratio can crop or letterbox sources."
    }
    Text { text: "Graphics adapter"; color: Theme.textSecondary; font.pixelSize: Theme.fontCaption; Layout.topMargin: Theme.space2 }
    GCombo {
        Layout.fillWidth: true
        Accessible.name: "Graphics adapter"
        model: root.studio ? root.studio.gpu.choices : []
        current: root.studio ? root.studio.gpu.saved : 0
        onPicked: (val) => root.studio.setGpuAdapter(val)
    }
    Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: root.studio && root.studio.gpu.restartNeeded ? Theme.warning : Theme.textTertiary
        font.pixelSize: Theme.fontCaption
        text: root.studio && root.studio.gpu.restartNeeded ? "Restart GetUp to render on " + (root.studio.gpu.choices.find(c => c.value === root.studio.gpu.saved) || { label: "the new adapter" }).label + "."
            : "GetUp renders on " + (root.studio ? root.studio.gpu.activeName : "") + ". Game capture only works when the game runs on the same GPU: on a laptop with two GPUs, pick the one the game uses, or set the game to the other in Windows graphics settings."
    }
    Item { Layout.fillHeight: true }
}
