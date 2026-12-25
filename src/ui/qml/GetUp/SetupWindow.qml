import QtQuick
import QtQuick.Dialogs
import QtQuick.Layouts
import QtQuick.Window
import GetUp

// The first start, and again from Settings: what to show, how it sounds, and the quality with the folder of the recordings. Sound and quality
// apply at once, as in Settings; the picture is added on reaching the last page. Closing it earlier leaves the scene as it is. Nothing
// here records or sends. A window of its own, like GDialog.
Window {
    id: root
    property var studio: null
    property int step: 0
    readonly property int last: 4
    property string display: "" // what was chosen to show, "" for nothing
    property string webcam: ""
    property var displays: []
    property var webcams: []
    signal streamWanted()

    readonly property var rec: studio ? studio.recordingSettings : ({ directory: "", videoEncoder: "" })
    readonly property var gpu: studio ? studio.gpu : ({ choices: [], saved: 0, restartNeeded: false })
    readonly property var video: studio ? studio.videoSettings : ({ width: 0, height: 0, fps: "" })
    readonly property string quality: video.width + "x" + video.height + "@" + video.fps
    readonly property var qualities: {
        const usual = [{ label: "1080p, 60 fps", value: "1920x1080@60" }, { label: "1080p, 30 fps", value: "1920x1080@30" },
                       { label: "720p, 60 fps", value: "1280x720@60" }, { label: "720p, 30 fps", value: "1280x720@30" }]
        return usual.some(q => q.value === quality) ? usual : usual.concat([{ label: video.width + "x" + video.height + ", " + video.fps + " fps", value: quality }])
    }
    function nameOf(list, value) { const found = list.find(e => e.value === value); return found ? found.label : "" }

    function open() {
        display = ""
        webcam = ""
        go(0)
        show()
        raise()
        requestActivate()
        logo.play()
    }
    function look() {
        displays = studio.targets("display")
        webcams = studio.targets("video_device") // only their names: a camera is switched on when it is added
    }
    function go(to) {
        if (to === 1) look()
        if (to === last) {
            const picks = []
            if (display !== "") picks.push({ kind: "display", value: display, label: "Screen" })
            if (webcam !== "") picks.push({ kind: "video_device", value: webcam, label: "Camera", corner: display !== "" })
            studio.finishSetup(picks)
        }
        step = to
        Qt.callLater(() => next.forceActiveFocus(Qt.TabFocusReason))
    }

    title: "Set up GetUp"
    flags: Qt.Dialog | Qt.MSWindowsFixedSizeDialogHint
    modality: Qt.ApplicationModal
    color: Theme.solid.surface
    width: 640 * Theme.textScale
    height: Math.min(460 * Theme.textScale, Screen.height - 90) // a page that does not fit scrolls
    onClosing: if (step < last) studio.finishSetup([])

    GSheet { anchors.fill: parent; radius: 0 }

    component Heading: Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.textPrimary
        font.pixelSize: Theme.fontPageTitle
        font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
        Accessible.name: text
    }
    component Say: Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.textSecondary
        font.pixelSize: Theme.fontBody
        lineHeight: 1.2
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }
    component Page: ColumnLayout { // a question, what helps to answer it, and its form
        id: page
        property string heading: ""
        property string say: ""
        default property alias rows: form.data
        spacing: Theme.space2
        RowLayout {
            Layout.fillWidth: true
            Heading { text: page.heading }
            Text {
                visible: root.step < root.last
                text: root.step + " of " + (root.last - 1)
                color: Theme.textSecondary
                font.pixelSize: Theme.fontControl
                font.features: { "tnum": 1 }
                Accessible.role: Accessible.StaticText
                Accessible.name: "Step " + text
            }
        }
        Say { text: page.say }
        SettingsPage {
            Layout.topMargin: Theme.space3
            studio: root.studio
            ColumnLayout { id: form; Layout.fillWidth: true; spacing: Theme.space2 }
        }
    }
    component Fact: SettingsPage.Entry { // a line of the summary
        property string value: ""
        visible: value !== ""
        Text {
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.controlHeight
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideMiddle
            text: parent.value
            color: Theme.textPrimary
            font.pixelSize: Theme.fontControl
            Accessible.role: Accessible.StaticText
            Accessible.name: parent.label + ": " + text
        }
    }

    Shortcut { sequence: "Escape"; onActivated: root.close() }
    FolderDialog { id: folder; title: "Recording folder"; onAccepted: root.studio.setRecordingSetting("directory", selectedFolder.toString()) }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space6
        spacing: Theme.space4
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: root.step
            ColumnLayout {
                spacing: Theme.space3
                Item { Layout.fillHeight: true }
                BrandLogo { id: logo; objectName: "logo"; Layout.alignment: Qt.AlignHCenter; Layout.preferredWidth: 320; Layout.preferredHeight: implicitHeight }
                Heading { Layout.topMargin: Theme.space4; horizontalAlignment: Text.AlignHCenter; font.pixelSize: Theme.fontDisplay; text: "Set up your studio" }
                Say { horizontalAlignment: Text.AlignHCenter; text: "What to show, how you sound and where recordings go. You can change all of it later." }
                Item { Layout.fillHeight: true }
            }
            Page {
                id: picture
                readonly property bool free: root.studio !== null && root.studio.items.length === 0
                heading: "What do you want to show?"
                say: "A screen, a camera or both. Games, windows, images and text are under Sources, whenever you want them."
                SettingsPage.Entry {
                    enabled: picture.free
                    label: "Screen"
                    GCombo {
                        objectName: "setupDisplay"
                        Layout.fillWidth: true
                        Accessible.name: "Screen"
                        model: [{ label: "None", value: "" }].concat(root.displays)
                        current: root.display
                        onPicked: (v) => root.display = v
                    }
                }
                SettingsPage.Entry {
                    enabled: picture.free
                    label: "Camera"
                    GCombo {
                        Layout.fillWidth: true
                        Accessible.name: "Camera"
                        model: [{ label: "None", value: "" }].concat(root.webcams)
                        current: root.webcam
                        onPicked: (v) => root.webcam = v
                    }
                }
                SettingsPage.Note {
                    objectName: "setupPictureNote"
                    visible: text !== ""
                    text: !picture.free ? "This scene already has sources, so the setup leaves it as it is. Add more under Sources."
                        : root.display !== "" && root.webcam !== "" ? "The camera goes in the lower right corner. Drag it in the preview to move it."
                        : root.webcams.length === 0 ? "No camera found. Connect it and look again." : ""
                }
                SettingsPage.Entry {
                    enabled: picture.free
                    GButton { compact: true; text: "Look again"; Accessible.name: "Look again for screens and cameras"; onClicked: root.look() }
                    Item { Layout.fillWidth: true }
                }
            }
            Page {
                heading: "How do you sound?"
                say: "The microphone is off until you choose one. Then talk: its bar should move."
                Repeater {
                    model: ["mic", "desktop"]
                    delegate: ColumnLayout {
                        id: input
                        required property string modelData
                        readonly property var info: root.studio && root.studio.audio[modelData] || ({ state: "off", deviceId: "" })
                        readonly property string name: modelData === "mic" ? "Microphone" : "Computer sound"
                        Layout.fillWidth: true
                        Layout.bottomMargin: Theme.space3
                        spacing: Theme.space2
                        SettingsPage.Entry {
                            label: input.name
                            GCombo {
                                Layout.fillWidth: true
                                Accessible.name: input.name
                                model: [{ label: "Off", value: "" }].concat(root.studio && root.step === 2 ? root.studio.audioDevices(input.modelData) : [])
                                current: input.info.deviceId
                                onPicked: (v) => root.studio.setAudioDevice(input.modelData, v)
                            }
                        }
                        AudioMeter {
                            readonly property var levels: root.studio && root.studio.audioLevels[input.modelData] || null
                            Layout.fillWidth: true
                            Layout.leftMargin: Theme.formLabel + Theme.space3
                            label: input.name
                            active: input.info.state === "present"
                            onLevelsChanged: levels ? feed(levels.peakL, levels.peakR, levels.magL, levels.magR) : clear()
                        }
                        SettingsPage.Note { visible: input.info.state === "missing"; color: Theme.warning; text: "That device is not connected. Choose another, or connect it." }
                    }
                }
            }
            Page {
                id: output
                readonly property string lock: root.studio === null || root.studio.recording.state === "idle" && root.studio.replay.state === "idle" && root.studio.streaming.state === "idle"
                    ? "" : "Stop the recording, the replay buffer and the stream to change this."
                heading: "Quality and recordings"
                say: "If a game stutters, try 30 fps, or the encoder of your graphics card so that the processor has less to do."
                SettingsPage.Note { visible: text !== ""; Layout.leftMargin: 0; color: Theme.warning; text: output.lock }
                SettingsPage.Entry {
                    enabled: output.lock === ""
                    label: "Quality"
                    GCombo {
                        objectName: "setupQuality"
                        Layout.fillWidth: true
                        Accessible.name: "Quality"
                        model: root.qualities
                        current: root.quality
                        onPicked: (v) => { root.studio.setVideoSetting("size", v.split("@")[0]); root.studio.setVideoSetting("fps", v.split("@")[1]) }
                    }
                }
                SettingsPage.Entry {
                    enabled: output.lock === ""
                    label: "Video encoder"
                    GCombo {
                        objectName: "setupEncoder"
                        Layout.fillWidth: true
                        Accessible.name: "Video encoder"
                        // H.264 only: every platform takes it. Settings has the rest.
                        model: (root.studio ? root.studio.videoEncoders : []).filter(e => e.codec === "h264" || e.id === root.rec.videoEncoder).map(e => ({ label: e.label, value: e.id }))
                        current: root.rec.videoEncoder || ""
                        onPicked: (v) => { root.studio.setRecordingSetting("videoEncoder", v); root.studio.setStreamSetting("videoEncoder", v) }
                    }
                }
                SettingsPage.Entry {
                    visible: root.gpu.choices.length > 1
                    label: "Graphics adapter"
                    GCombo {
                        objectName: "setupAdapter"
                        Layout.fillWidth: true
                        Accessible.name: "Graphics adapter"
                        model: root.gpu.choices
                        current: root.gpu.saved
                        onPicked: (v) => root.studio.setGpuAdapter(v)
                    }
                }
                SettingsPage.Note {
                    visible: root.gpu.choices.length > 1
                    color: root.gpu.restartNeeded ? Theme.warning : Theme.textTertiary
                    text: root.gpu.restartNeeded ? "GetUp uses it from the next time it opens." : "Choose the one that runs your games: GetUp cannot capture a game that runs on another."
                }
                RowLayout {
                    enabled: output.lock === ""
                    Layout.fillWidth: true
                    spacing: Theme.space2
                    SettingsPage.Field { label: "Recording folder"; value: root.rec.directory || ""; onCommitted: (v) => root.studio.setRecordingSetting("directory", v) }
                    GButton {
                        text: "Browse\u2026"
                        Accessible.name: "Browse for the recording folder"
                        onClicked: { folder.currentFolder = root.studio.recordingFolder(); folder.open() }
                    }
                }
            }
            Page {
                heading: "Your studio is ready"
                say: "Nothing is recorded or sent until you press Record or Go live. To stream, choose a platform: GetUp says what each one asks for."
                Fact { label: "Screen"; value: root.nameOf(root.displays, root.display) }
                Fact { label: "Camera"; value: root.nameOf(root.webcams, root.webcam) }
                Fact { label: "Microphone"; value: root.studio && root.studio.audio.mic && root.studio.audio.mic.deviceId !== "" ? "On" : "Off" }
                Fact { label: "Quality"; value: root.nameOf(root.qualities, root.quality) }
                Fact { label: "Recordings"; value: root.rec.directory || "" }
            }
        }
        Text { // why something was refused
            objectName: "setupMessage"
            visible: text !== "" && root.step > 0
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: root.studio && root.step < root.last ? root.studio.message : ""
            color: Theme.warning
            font.pixelSize: Theme.fontCaption
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space2
            GDialog.Choice { objectName: "setupSkip"; visible: root.step < root.last; text: "Skip setup"; onClicked: root.close() }
            GDialog.Choice { objectName: "setupStream"; visible: root.step === root.last; text: "Set up streaming"; onClicked: { root.close(); root.streamWanted() } }
            Item { Layout.fillWidth: true }
            GDialog.Choice { objectName: "setupBack"; visible: root.step > 0 && root.step < root.last; text: "Back"; onClicked: root.go(root.step - 1) }
            GDialog.Choice {
                id: next
                objectName: "setupNext"
                primary: true
                text: ["Start", "Next", "Next", "Finish", "Open the studio"][root.step]
                onClicked: root.step === root.last ? root.close() : root.go(root.step + 1)
            }
        }
    }
}
