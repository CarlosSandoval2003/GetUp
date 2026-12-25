import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import GetUp

// MKV recordings to MP4 without re-encoding, one after another. Works while recording or streaming.
ColumnLayout {
    id: root
    property var studio: null
    readonly property var jobs: studio ? studio.conversions : []
    readonly property var rec: studio ? studio.recording : ({ state: "idle" })
    readonly property bool active: jobs.some(isActive)
    function isActive(j) { return j.state === "queued" || j.state === "working" }
    spacing: Theme.space2

    Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.textTertiary
        font.pixelSize: Theme.fontCaption
        text: "Makes an MP4 copy of an MKV recording, for editors and players that need MP4. Same quality and tracks; the recording stays where it is."
    }
    GButton {
        objectName: "convertLast"
        Layout.fillWidth: true
        text: "Convert last recording"
        enabled: root.rec.state === "idle" && /\.mkv$/i.test(root.rec.path || "")
        onClicked: root.studio.convertLastRecording()
    }
    GButton {
        Layout.fillWidth: true
        text: "Choose recordings…"
        enabled: root.studio !== null && root.studio.engineReady
        onClicked: { files.currentFolder = root.studio.recordingFolder(); files.open() }
    }
    Text {
        visible: root.jobs.length === 0
        Layout.fillWidth: true
        Layout.topMargin: Theme.space2
        wrapMode: Text.WordWrap
        color: Theme.textSecondary
        font.pixelSize: Theme.fontBody
        text: "No conversions yet. Record something in MKV, or choose recordings you already have."
    }
    ListView {
        id: list
        objectName: "conversionList"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: Theme.space1
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { Accessible.ignored: true }
        model: root.jobs.length // a count, not the list: progress must not rebuild the rows and drop the keyboard focus
        delegate: Rectangle {
            id: row
            required property int index
            readonly property var job: root.jobs[index] || ({ name: "", state: "", percent: 0, note: "", target: "" })
            readonly property bool running: root.isActive(job)
            readonly property bool again: job.state === "failed" || job.state === "cancelled"
            readonly property string status: job.state === "queued" ? "Waiting"
                                           : job.state === "working" ? "Converting, " + job.percent + " %"
                                           : job.state === "done" ? "Converted to " + job.target
                                           : job.state === "cancelled" ? "Cancelled" : "Not converted"
            width: list.width
            height: body.implicitHeight + Theme.space2 * 2
            radius: Theme.radiusMd
            color: Theme.surfaceRaised
            Accessible.role: Accessible.ListItem
            Accessible.name: job.name + ", " + status + (job.note !== "" ? ". " + job.note : "")
            ColumnLayout {
                id: body
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: Theme.space2
                spacing: Theme.space1
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space2
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        Text {
                            Layout.fillWidth: true
                            text: row.job.name
                            elide: Text.ElideMiddle // the date is at the start, the number of a second take at the end
                            color: Theme.textPrimary
                            font.pixelSize: Theme.fontBody
                            Accessible.ignored: true
                        }
                        Text {
                            Layout.fillWidth: true
                            text: row.status
                            elide: Text.ElideMiddle
                            color: row.job.state === "failed" ? Theme.danger : row.job.state === "done" ? Theme.success : Theme.textSecondary
                            font.pixelSize: Theme.fontCaption
                            Accessible.ignored: true
                        }
                    }
                    GButton {
                        objectName: "conversionAction"
                        visible: row.running || row.again
                        Layout.minimumWidth: implicitWidth
                        compact: true
                        text: row.running ? "Cancel" : "Try again"
                        Accessible.name: (row.running ? "Cancel converting " : "Try again to convert ") + row.job.name
                        onClicked: row.running ? root.studio.cancelConversion(row.job.id) : root.studio.convertToMp4([row.job.url])
                    }
                }
                Rectangle {
                    visible: row.job.state === "working"
                    Layout.fillWidth: true
                    Layout.preferredHeight: Theme.space1
                    radius: height / 2
                    color: Theme.surfaceSelected
                    border.width: Theme.highContrast ? 1 : 0
                    border.color: Theme.borderControl
                    Rectangle {
                        width: parent.width * row.job.percent / 100
                        height: parent.height
                        radius: parent.radius
                        color: Theme.accent
                    }
                }
                Text {
                    visible: text !== ""
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: row.job.note
                    color: Theme.textPrimary
                    font.pixelSize: Theme.fontCaption
                    Accessible.ignored: true
                }
            }
        }
    }
    Text {
        visible: root.active
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.textTertiary
        font.pixelSize: Theme.fontCaption
        text: "Closing GetUp cancels the conversions that are not finished."
    }
    GButton {
        objectName: "conversionsClear"
        visible: root.jobs.length > 0
        Layout.fillWidth: true
        text: "Clear finished from the list"
        enabled: root.jobs.some(j => !root.isActive(j))
        onClicked: root.studio.clearConversions()
    }
    FileDialog {
        id: files
        objectName: "convertDialog"
        title: "Choose recordings to convert"
        fileMode: FileDialog.OpenFiles
        nameFilters: ["MKV recordings (*.mkv)"]
        onAccepted: root.studio.convertToMp4(selectedFiles)
    }
}
