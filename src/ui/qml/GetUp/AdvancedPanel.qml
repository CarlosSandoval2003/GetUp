import QtCore
import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import GetUp

SettingsPage {
    id: root
    readonly property var gpu: studio ? studio.gpu : ({ choices: [], saved: 0, activeName: "", restartNeeded: false })
    readonly property var rec: studio ? studio.recordingSettings : ({})
    readonly property var stream: studio ? studio.streamSettings : ({})
    property url report // the last one saved
    property string reportProblem: ""
    function saveReport(file) {
        reportProblem = studio.saveReport(file)
        report = reportProblem === "" ? file : ""
        Qt.callLater(reveal, note) // to be read before sharing it
    }
    SettingsPage.Group {
        title: "Video"
        SettingsPage.Entry {
            label: "Graphics adapter"
            also: "graphics card"
            GCombo {
                Layout.fillWidth: true
                objectName: "adapter"
                spokenName: "Graphics adapter"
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
        SettingsPage.Note { text: "Tokens: %CCYY year, %MM month, %DD day, %hh hour, %mm minute, %ss second. Replays use it too, with \"Replay \" in front, and vertical files with \"vertical\" at the end. An existing file is never overwritten." }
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
    SettingsPage.Group {
        title: "If something goes wrong"
        SettingsPage.Entry {
            label: "Report"
            also: "diagnostics log problem error crash help support"
            GButton {
                objectName: "saveReport"
                text: "Save a report\u2026"
                enabled: root.studio !== null
                onClicked: {
                    where.selectedFile = where.currentFolder + "/GetUp report " + Qt.formatDateTime(new Date(), "yyyy-MM-dd HHmm") + ".txt"
                    where.open()
                }
            }
            GButton { objectName: "openReport"; visible: root.report.toString() !== ""; text: "Open the report"; onClicked: Qt.openUrlExternally(root.report) }
            Item { Layout.fillWidth: true }
        }
        SettingsPage.Note {
            id: note
            objectName: "reportNote"
            color: root.reportProblem !== "" ? Theme.warning : Theme.textTertiary
            text: root.reportProblem !== "" ? root.reportProblem
                : (root.report.toString() !== "" ? "Saved. " : "") + "A text file with your settings, the last errors and what the engine wrote, for whoever helps you. GetUp does not send it to anyone. Stream keys, server paths and your Windows user name are taken out. The names of your sources, devices, programs and files are in it, so read it before you share it."
        }
    }
    SettingsPage.Group {
        title: "About GetUp"
        SettingsPage.Entry {
            label: "Licenses"
            also: "version credits notices open source OBS FFmpeg Qt"
            GButton { objectName: "openNotices"; text: "Open the licenses"; enabled: root.studio !== null; onClicked: Qt.openUrlExternally(root.studio.notices) }
            Item { Layout.fillWidth: true }
        }
        SettingsPage.Note { text: "GetUp " + Qt.application.version + " is free software under the GNU GPL, version 3 or later, and comes without warranty. Its engine is the one of OBS Studio, and it uses FFmpeg, x264, Qt and the work of others. The file says who they are and under which license. GetUp is not part of those projects." }
    }
    FileDialog {
        id: where
        title: "Save the report"
        fileMode: FileDialog.SaveFile
        currentFolder: StandardPaths.writableLocation(StandardPaths.DocumentsLocation)
        nameFilters: ["Text file (*.txt)"]
        defaultSuffix: "txt"
        onAccepted: root.saveReport(selectedFile)
    }
}
