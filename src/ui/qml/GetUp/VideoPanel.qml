import QtQuick
import QtQuick.Layouts
import GetUp

// Canvas size and frame rate of the active profile. Applied at once; refused while recording or streaming.
// Scenes are rescaled with the canvas height by the engine, so a layout keeps its proportions.
SettingsPage {
    id: root
    readonly property var v: studio ? studio.videoSettings : ({ width: 0, height: 0, fps: "" })
    SettingsPage.Group {
        title: "Canvas"
        lock: root.studio && (root.studio.recording.state !== "idle" || root.studio.streaming.state !== "idle") ? "Stop the recording and the stream to change the video settings." : ""
        SettingsPage.Entry {
            label: "Resolution"
            also: "canvas size 720p 1080p 1440p 4k"
            GCombo {
                Layout.fillWidth: true
                spokenName: "Resolution"
                model: [
                    { label: "1920x1080", value: "1920x1080" }, { label: "1280x720", value: "1280x720" },
                    { label: "2560x1440", value: "2560x1440" }, { label: "3840x2160", value: "3840x2160" },
                    { label: "Vertical 1080x1920", value: "1080x1920" } ]
                current: root.v.width + "x" + root.v.height
                onPicked: (val) => root.studio.setVideoSetting("size", val)
            }
        }
        SettingsPage.Field {
            label: "Width"; unit: "px"; numeric: true; from: 320; to: 7680
            value: root.v.width
            onCommitted: (n) => root.studio.setVideoSetting("width", n)
        }
        SettingsPage.Field {
            label: "Height"; unit: "px"; numeric: true; from: 240; to: 4320
            value: root.v.height
            onCommitted: (n) => root.studio.setVideoSetting("height", n)
        }
        SettingsPage.Entry {
            label: "Frames per second"
            also: "fps frame rate"
            GCombo {
                Layout.fillWidth: true
                spokenName: "Frames per second"
                model: root.studio ? root.studio.videoFpsChoices : []
                current: root.v.fps
                onPicked: (val) => root.studio.setVideoSetting("fps", val)
            }
        }
        SettingsPage.Note { text: "Recording and streaming use this size. Sizes must be even. Scenes are rescaled in proportion to the canvas height; changing the aspect ratio can crop or letterbox sources. To have a horizontal and a vertical picture at once, leave this horizontal and use Vertical format, under the preview." }
    }
}
