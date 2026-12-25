import QtQuick
import QtQuick.Layouts
import GetUp

SettingsPage {
    id: root
    readonly property var gpu: studio ? studio.gpu : ({ choices: [], saved: 0, activeName: "", restartNeeded: false })
    readonly property var rec: studio ? studio.recordingSettings : ({})
    readonly property var stream: studio ? studio.streamSettings : ({})
    SettingsPage.Group {
        title: "Video"
        SettingsPage.Entry {
            label: "Graphics adapter"
            GCombo {
                Layout.fillWidth: true
                objectName: "adapter"
                Accessible.name: "Graphics adapter"
                model: root.gpu.choices
                current: root.gpu.saved
                onPicked: (v) => root.studio.setGpuAdapter(v)
            }
        }
        SettingsPage.Note {
            color: root.gpu.restartNeeded ? Theme.warning : Theme.textTertiary
            text: root.gpu.restartNeeded ? "Restart GetUp to render on " + (root.gpu.choices.find(c => c.value === root.gpu.saved) || { label: "the new adapter" }).label + "."
                : "GetUp renders on " + root.gpu.activeName + ". Game capture only works when the game runs on the same GPU: on a laptop with two GPUs, pick the one the game uses, or set the game to the other in Windows graphics settings."
        }
    }
    SettingsPage.Group {
        title: "Recording"
        lock: root.recordingLock
        SettingsPage.Field {
            label: "File name format"
            value: root.rec.filenameFormat !== undefined ? root.rec.filenameFormat : ""
            onCommitted: (v) => root.studio.setRecordingSetting("filenameFormat", v)
        }
        SettingsPage.Note { text: "Tokens: %CCYY year, %MM month, %DD day, %hh hour, %mm minute, %ss second. Replays use it too, with \"Replay \" in front. An existing file is never overwritten." }
    }
    SettingsPage.Group {
        title: "Stream delay"
        lock: root.streamLock
        SettingsPage.Field {
            numeric: true
            from: 0
            to: 900
            label: "Duration"
            unit: "s"
            value: root.stream.delay
            onCommitted: (v) => root.studio.setStreamSetting("delay", v)
        }
        SettingsPage.Note { text: "Holds the stream back by this long. Stopping waits for it to empty. 0 turns it off." }
    }
    SettingsPage.Group {
        title: "Automatically reconnect"
        lock: root.streamLock
        SettingsPage.Field {
            numeric: true
            from: 0
            to: 100
            label: "Maximum attempts"
            value: root.stream.retries
            onCommitted: (v) => root.studio.setStreamSetting("retries", v)
        }
        SettingsPage.Note { text: "How often GetUp tries again when the connection drops. 0 turns it off." }
    }
}
