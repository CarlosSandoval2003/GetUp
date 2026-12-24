import QtQuick
import QtQuick.Layouts
import QtQuick.Window
import GetUp

// Asked when GetUp is closed while something runs or could not be saved. A window of its own, because the native preview
// paints over anything drawn inside the main one.
Window {
    id: root
    property var studio: null
    property bool stopping: false // the user chose to close: waiting until the files are finished
    property bool withRecording: false
    property string recordError: ""
    signal confirmed()

    readonly property bool cameraOn: studio !== null && studio.virtualCam.state !== "idle"
    readonly property bool busy: studio !== null && (studio.streaming.state !== "idle" || studio.recording.state !== "idle" || studio.replay.state !== "idle" || cameraOn)
    readonly property bool unsaved: studio !== null && studio.saving.error !== ""
    readonly property var reasons: {
        const out = []
        if (!studio) return out
        const going = studio.destinations.filter(d => d.state !== "idle"), trying = d => d.state === "connecting" || d.cancelling
        const calls = going.filter(trying).map(d => d.name), streams = going.filter(d => !trying(d)).map(d => d.name)
        if (calls.length > 0) out.push("GetUp is connecting to " + calls.join(", ") + ". The attempt will be cancelled. That can take up to 30 s if the server does not answer.")
        if (streams.length > 0) out.push("You are streaming to " + streams.join(", ") + ". The stream will end.")
        if (studio.recording.state !== "idle") out.push("A recording is in progress. It will be stopped and saved.")
        if (studio.replay.state !== "idle") out.push("The replay buffer is on. What you did not save from it will be lost.")
        if (cameraOn) out.push("The virtual camera is on. Programs that use it will lose the picture.")
        if (studio.conversions.some(c => c.state === "queued" || c.state === "working")) out.push("A conversion to MP4 is not finished. It will be cancelled; the recording stays.")
        if (recordError !== "") out.push("The recording may be incomplete: " + recordError)
        if (unsaved) out.push("Your latest changes are not saved: " + studio.saving.error)
        return out
    }
    function ask() {
        recordError = ""
        stopping = false
        show()
        raise()
        requestActivate()
        keep.forceActiveFocus(Qt.TabFocusReason)
    }
    function proceed() {
        if (!busy) return confirmed()
        recordError = ""
        withRecording = studio.recording.state !== "idle"
        stopping = true
        if (studio.streaming.state !== "idle" && studio.streaming.state !== "stopping") studio.stopStreaming()
        if (withRecording && studio.recording.state !== "stopping") studio.stopRecording()
        if (studio.replay.state !== "idle" && studio.replay.state !== "stopping") studio.stopReplay()
        if (studio.virtualCam.state === "running") studio.stopVirtualCam()
    }
    onBusyChanged: {
        if (busy || !stopping) return
        stopping = false
        if (withRecording) recordError = studio.recording.error
        if (recordError === "") Qt.callLater(confirmed)
    }
    onVisibleChanged: if (!visible) stopping = false // kept open: what was asked to stop still stops

    title: "Close GetUp"
    flags: Qt.Dialog | Qt.MSWindowsFixedSizeDialogHint
    modality: Qt.ApplicationModal
    color: Theme.surface
    width: 460
    height: body.implicitHeight + Theme.space6 * 2

    component Choice: GButton {
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
    }
    Shortcut { sequence: "Escape"; onActivated: root.close() }
    ColumnLayout {
        id: body
        x: Theme.space6
        y: Theme.space6
        width: parent.width - Theme.space6 * 2
        spacing: Theme.space3
        Text {
            text: root.stopping ? "Finishing before closing\u2026" : "Close GetUp?"
            color: Theme.textPrimary
            font.pixelSize: Theme.fontSectionTitle
            font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Repeater {
            model: root.reasons.length > 0 ? root.reasons : ["Nothing is running and everything is saved."]
            delegate: Text {
                required property string modelData
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.textPrimary
                font.pixelSize: Theme.fontBody
                text: modelData
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
        }
        Flow {
            Layout.fillWidth: true
            Layout.topMargin: Theme.space2
            spacing: Theme.space2
            Choice {
                objectName: "closeRetry"
                visible: root.unsaved
                primary: true
                enabled: !root.stopping
                text: "Try saving again"
                onClicked: { root.studio.saveNow(); if (root.reasons.length === 0) root.confirmed() }
            }
            Choice {
                id: keep
                objectName: "closeKeep"
                primary: !root.unsaved
                text: "Keep GetUp open"
                onClicked: root.close()
            }
            Choice {
                objectName: "closeAnyway"
                danger: true
                busy: root.stopping
                enabled: !root.stopping
                text: (root.busy ? "Stop and close" : "Close") + (root.unsaved ? " without saving" : "")
                onClicked: root.proceed()
            }
        }
    }
}
