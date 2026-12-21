import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Window
import GetUp

Window {
    id: win
    // Start inside the usable desktop on small or scaled screens; the minimum size stays a hard floor.
    width: Math.max(minimumWidth, Math.min(1280, Screen.desktopAvailableWidth * 0.92))
    height: Math.max(minimumHeight, Math.min(720, Screen.desktopAvailableHeight * 0.92))
    minimumWidth: 900
    minimumHeight: 520
    x: Math.max(0, (Screen.desktopAvailableWidth - width) / 2)
    y: Math.max(0, (Screen.desktopAvailableHeight - height) / 2)
    visible: true
    title: "GetUp"
    color: Theme.canvas

    // Set from C++ (main.cpp); null in the offscreen smoke test, which has no engine.
    property var studio: null
    // Right panel: the source list (with the add-source flow) or the inspector of the selected source.
    property string rightTab: "sources"
    property bool managingLibrary: false // the scenes column shows collections/profiles instead of the scene list
    property string outputTab: "stream" // which output the Output tab edits: stream | record | video
    function clock(sec) {
        const s = Math.floor(sec), p = n => (n < 10 ? "0" : "") + n
        return p(Math.floor(s / 3600)) + ":" + p(Math.floor(s / 60) % 60) + ":" + p(s % 60)
    }

    function toggleRecording() {
        if (!studio || !studio.engineReady) return
        const st = studio.recording.state
        if (st === "idle") studio.startRecording()
        else if (st !== "stopping") studio.stopRecording()
    }
    // Window shortcuts. A focused text field keeps its own Ctrl+Z (it overrides the shortcut). Go live has no key on purpose:
    // a stray key must never start a broadcast.
    Shortcut { objectName: "shortcutUndo"; sequences: [StandardKey.Undo]; enabled: win.studio !== null && win.studio.canUndo; onActivated: win.studio.undo() }
    Shortcut { objectName: "shortcutRedo"; sequences: [StandardKey.Redo, "Ctrl+Y"]; enabled: win.studio !== null && win.studio.canRedo; onActivated: win.studio.redo() }
    Shortcut { objectName: "shortcutRecord"; sequence: "Ctrl+Shift+R"; enabled: win.studio !== null; onActivated: win.toggleRecording() }

    RowLayout {
        anchors.fill: parent
        anchors.margins: Theme.space3
        spacing: Theme.space3

        // ---- scenes ----
        Rectangle {
            Layout.preferredWidth: 220
            Layout.fillHeight: true
            radius: Theme.radiusLg
            color: Theme.surface
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: Theme.space3
                spacing: Theme.space2
                Text {
                    text: "Scenes"
                    color: Theme.textPrimary
                    font.pixelSize: Theme.fontGroupTitle
                    font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space1
                    GCombo {
                        Layout.fillWidth: true
                        enabled: win.studio && win.studio.collections.length > 0
                        Accessible.name: "Scene collection"
                        model: win.studio ? win.studio.collections.map(c => ({ label: c.name, value: c.id })) : []
                        current: { if (win.studio) for (const c of win.studio.collections) if (c.active) return c.id; return "" }
                        onPicked: (v) => win.studio.librarySwitch("collection", v)
                    }
                    GButton {
                        text: win.managingLibrary ? "Done" : "Manage"
                        Accessible.name: win.managingLibrary ? "Close collections and profiles" : "Manage collections and profiles"
                        onClicked: win.managingLibrary = !win.managingLibrary
                    }
                }
                LibraryPanel {
                    visible: win.managingLibrary
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    studio: win.studio
                }
                ListView {
                    id: sceneList
                    visible: !win.managingLibrary
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: Theme.space1
                    model: win.studio ? win.studio.scenes : []
                    activeFocusOnTab: true
                    delegate: Rectangle {
                        required property var modelData
                        width: sceneList.width
                        height: Theme.controlHeight + Theme.space1
                        radius: Theme.radiusMd
                        color: modelData.program ? Theme.surfaceSelected : sceneMouse.containsMouse ? Theme.surfaceRaised : "transparent"
                        border.width: activeFocus ? 2 : 0
                        border.color: Theme.accent
                        activeFocusOnTab: true
                        Keys.onReturnPressed: win.studio.selectScene(modelData.id)
                        Keys.onSpacePressed: win.studio.selectScene(modelData.id)
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.left: parent.left
                            anchors.right: liveTag.left
                            anchors.margins: Theme.space2
                            text: modelData.name
                            elide: Text.ElideRight
                            color: Theme.textPrimary
                            font.pixelSize: Theme.fontBody
                        }
                        Text {
                            id: liveTag
                            visible: modelData.program
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.right: parent.right
                            anchors.margins: Theme.space2
                            text: "On air"
                            color: Theme.accent
                            font.pixelSize: Theme.fontCaption
                        }
                        MouseArea {
                            id: sceneMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: win.studio.selectScene(modelData.id)
                        }
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData.name + (modelData.program ? ", on air" : "")
                        Accessible.checked: modelData.program
                        Accessible.onPressAction: win.studio.selectScene(modelData.id)
                    }
                }
                RowLayout {
                    visible: !win.managingLibrary
                    Layout.fillWidth: true
                    spacing: Theme.space1
                    GButton {
                        Layout.fillWidth: true
                        text: "Add"
                        onClicked: win.studio.addScene("Scene " + (win.studio.scenes.length + 1))
                    }
                    GButton {
                        Layout.fillWidth: true
                        text: "Copy"
                        enabled: win.studio && win.studio.scenes.length > 0
                        onClicked: {
                            for (const s of win.studio.scenes)
                                if (s.program) win.studio.duplicateScene(s.id)
                        }
                    }
                    GButton {
                        Layout.fillWidth: true
                        text: "Delete"
                        enabled: win.studio && win.studio.scenes.length > 1
                        onClicked: {
                            // the program scene cannot be deleted: cut to the next one first, then delete the old one
                            let cur = null, other = null
                            for (const s of win.studio.scenes) { if (s.program) cur = s.id; else if (!other) other = s.id }
                            if (cur && other) { win.studio.selectScene(other); win.studio.deleteScene(cur) }
                        }
                    }
                }
            }
        }

        // ---- preview ----
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.space2

            Rectangle { // what loading the saved setup did (crash recovery, left-out sources); stays until dismissed
                visible: win.studio !== null && win.studio.notice !== ""
                Layout.fillWidth: true
                implicitHeight: noticeRow.implicitHeight + Theme.space2 * 2
                radius: Theme.radiusMd
                color: Theme.surface
                border.width: 1
                border.color: Theme.warning
                RowLayout {
                    id: noticeRow
                    anchors.fill: parent
                    anchors.margins: Theme.space2
                    spacing: Theme.space2
                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        color: Theme.textPrimary
                        font.pixelSize: Theme.fontCaption
                        text: win.studio ? win.studio.notice : ""
                        Accessible.role: Accessible.AlertMessage
                        Accessible.name: text
                    }
                    GButton { text: "Dismiss"; onClicked: win.studio.dismissNotice() }
                }
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: Theme.radiusLg
                color: Theme.canvas
                border.width: 1
                border.color: Theme.borderSubtle
                clip: true

                PreviewHost {
                    id: preview
                    objectName: "previewHost"
                    // The native child window paints above QML, so it must be hidden for the error text below to show.
                    visible: win.studio !== null && win.studio.engineReady
                    anchors.fill: parent
                    anchors.margins: 1
                }
                Text {
                    anchors.centerIn: parent
                    visible: win.studio === null || !win.studio.engineReady
                    width: parent.width - Theme.space6 * 2
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    color: win.studio && win.studio.engineError.length > 0 ? Theme.danger : Theme.textSecondary
                    font.pixelSize: Theme.fontBody
                    text: win.studio === null ? "Engine not connected (development shell)"
                                              : win.studio.engineError.length > 0 ? "Engine unavailable: " + win.studio.engineError
                                                                                  : "Starting engine..."
                    Accessible.name: text
                }
            }

            AudioMixer {
                Layout.fillWidth: true
                Layout.preferredHeight: implicitHeight
                studio: win.studio
                onChooseDevice: win.rightTab = "audio"
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space2
                GButton {
                    text: "Undo"
                    enabled: win.studio && win.studio.canUndo
                    onClicked: win.studio.undo()
                }
                GButton {
                    text: "Redo"
                    enabled: win.studio && win.studio.canRedo
                    onClicked: win.studio.redo()
                }
                Text {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    color: Theme.warning
                    font.pixelSize: Theme.fontCaption
                    text: win.studio ? win.studio.message : ""
                    Accessible.role: Accessible.StaticText
                    Accessible.name: text
                }
                Text {
                    // Status of the output: always visible, because a recording must never run unnoticed.
                    readonly property var rec: win.studio ? win.studio.recording : ({ state: "idle" })
                    visible: rec.state !== "idle"
                    color: rec.state === "recording" ? Theme.danger : Theme.textSecondary
                    font.pixelSize: Theme.fontControl
                    font.weight: Font.DemiBold
                    text: (rec.state === "recording" ? "REC " : rec.state === "starting" ? "Starting " : "Finishing ") +
                          win.clock(rec.seconds) + "  " + (rec.bytes / 1048576).toFixed(1) + " MB" +
                          (rec.dropped > 0 ? "  dropped " + rec.dropped : "")
                    Accessible.role: Accessible.StaticText
                    Accessible.name: text
                }
                Text {
                    readonly property var str: win.studio ? win.studio.streaming : ({ state: "idle" })
                    visible: str.state !== "idle"
                    color: str.state === "live" ? Theme.danger : Theme.warning
                    font.pixelSize: Theme.fontControl
                    font.weight: Font.DemiBold
                    text: (str.state === "live" ? "LIVE " : str.state === "connecting" ? "Connecting " : str.state === "reconnecting" ? "Reconnecting " : "Ending ") +
                          (str.state === "live" || str.state === "stopping" ? win.clock(str.seconds) + "  " + Math.round(str.kbps) + " kbps" : "") +
                          (str.dropped > 0 ? "  dropped " + str.dropped : "")
                    Accessible.role: Accessible.StaticText
                    Accessible.name: text + " to " + str.host
                }
                GButton {
                    readonly property string st: win.studio ? win.studio.streaming.state : "idle"
                    enabled: win.studio !== null && win.studio.engineReady && st !== "stopping"
                    text: st === "idle" ? "Go live" : "Stop stream"
                    Accessible.description: st === "idle" ? "Starts sending video and audio to the server chosen in Output, Stream" : "Stops sending to " + win.studio.streaming.host
                    onClicked: st === "idle" ? win.studio.startStreaming() : win.studio.stopStreaming()
                }
                GButton {
                    readonly property string st: win.studio ? win.studio.recording.state : "idle"
                    primary: st === "idle"
                    enabled: win.studio !== null && win.studio.engineReady && st !== "stopping"
                    text: st === "idle" ? "Record" : "Stop recording"
                    Accessible.description: "Shortcut Ctrl+Shift+R"
                    onClicked: win.toggleRecording()
                }
            }
        }

        // ---- items of the on-air scene ----
        Rectangle {
            Layout.preferredWidth: 300
            Layout.fillHeight: true
            radius: Theme.radiusLg
            color: Theme.surface
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: Theme.space3
                spacing: Theme.space2
                Text {
                    text: win.rightTab === "sources" ? "Sources in this scene" : win.rightTab === "inspector" ? "Inspector" : win.rightTab === "audio" ? "Audio devices" : win.outputTab === "stream" ? "Stream settings" : win.outputTab === "video" ? "Video settings" : "Recording settings"
                    color: Theme.textPrimary
                    font.pixelSize: Theme.fontGroupTitle
                    font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space1
                    GButton {
                        Layout.fillWidth: true
                        text: "Sources"
                        primary: win.rightTab === "sources"
                        Accessible.description: win.rightTab === "sources" ? "Selected" : ""
                        onClicked: win.rightTab = "sources"
                    }
                    GButton {
                        Layout.fillWidth: true
                        text: "Inspector"
                        primary: win.rightTab === "inspector"
                        Accessible.description: win.rightTab === "inspector" ? "Selected" : ""
                        onClicked: win.rightTab = "inspector"
                    }
                    GButton {
                        Layout.fillWidth: true
                        text: "Output"
                        primary: win.rightTab === "output"
                        Accessible.description: win.rightTab === "output" ? "Selected" : ""
                        onClicked: win.rightTab = "output"
                    }
                    GButton {
                        Layout.fillWidth: true
                        text: "Audio"
                        primary: win.rightTab === "audio"
                        Accessible.description: win.rightTab === "audio" ? "Selected" : ""
                        onClicked: win.rightTab = "audio"
                    }
                }
                AudioPanel {
                    visible: win.rightTab === "audio"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    studio: win.studio
                }
                RowLayout {
                    visible: win.rightTab === "output"
                    Layout.fillWidth: true
                    spacing: Theme.space1
                    GButton {
                        Layout.fillWidth: true
                        text: "Stream"
                        primary: win.outputTab === "stream"
                        Accessible.description: win.outputTab === "stream" ? "Selected" : ""
                        onClicked: win.outputTab = "stream"
                    }
                    GButton {
                        Layout.fillWidth: true
                        text: "Record"
                        primary: win.outputTab === "record"
                        Accessible.description: win.outputTab === "record" ? "Selected" : ""
                        onClicked: win.outputTab = "record"
                    }
                    GButton {
                        Layout.fillWidth: true
                        text: "Video"
                        primary: win.outputTab === "video"
                        Accessible.description: win.outputTab === "video" ? "Selected" : ""
                        onClicked: win.outputTab = "video"
                    }
                }
                StreamPanel {
                    visible: win.rightTab === "output" && win.outputTab === "stream"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    studio: win.studio
                }
                VideoPanel {
                    visible: win.rightTab === "output" && win.outputTab === "video"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    studio: win.studio
                }
                OutputPanel {
                    visible: win.rightTab === "output" && win.outputTab === "record"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    studio: win.studio
                }
                Inspector {
                    visible: win.rightTab === "inspector"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    studio: win.studio
                }
                Text {
                    visible: win.rightTab === "sources" && itemList.count === 0
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontBody
                    text: "This scene is empty. Add a source below; the preview shows what is being recorded or streamed."
                }
                ListView {
                    id: itemList
                    visible: win.rightTab === "sources"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: Theme.space1
                    model: win.studio ? win.studio.items : []
                    delegate: Rectangle {
                        id: itemRow
                        required property var modelData
                        readonly property bool selected: win.studio !== null && win.studio.selection.id === modelData.id
                        function choose() { win.studio.selectItem(modelData.id); win.rightTab = "inspector" }
                        width: itemList.width
                        height: Theme.controlHeight + Theme.space2
                        radius: Theme.radiusMd
                        color: selected ? Theme.surfaceSelected : Theme.surfaceRaised
                        border.width: activeFocus ? 2 : 0
                        border.color: Theme.accent
                        activeFocusOnTab: true
                        Keys.onReturnPressed: choose()
                        Keys.onSpacePressed: choose()
                        Accessible.role: Accessible.ListItem
                        Accessible.name: modelData.name
                        Accessible.description: "Opens the inspector"
                        Accessible.selected: selected
                        Accessible.onPressAction: choose()
                        // Below the row's buttons in z-order, so they keep their own clicks.
                        MouseArea { anchors.fill: parent; onClicked: itemRow.choose() }
                        RowLayout {
                            anchors.fill: parent
                            anchors.margins: Theme.space1
                            spacing: Theme.space1
                            Text {
                                Layout.fillWidth: true
                                Layout.leftMargin: Theme.space1
                                text: modelData.name
                                elide: Text.ElideRight
                                color: modelData.visible ? Theme.textPrimary : Theme.textTertiary
                                font.pixelSize: Theme.fontBody
                            }
                            GButton { text: "\u2191"; Accessible.name: "Move " + modelData.name + " up"; onClicked: win.studio.moveItem(modelData.id, 1) }
                            GButton { text: "\u2193"; Accessible.name: "Move " + modelData.name + " down"; onClicked: win.studio.moveItem(modelData.id, -1) }
                            GButton {
                                text: modelData.visible ? "Hide" : "Show"
                                Accessible.name: (modelData.visible ? "Hide " : "Show ") + modelData.name
                                onClicked: win.studio.setVisible(modelData.id, !modelData.visible)
                            }
                            GButton {
                                text: modelData.locked ? "Unlock" : "Lock"
                                Accessible.name: (modelData.locked ? "Unlock " : "Lock ") + modelData.name
                                onClicked: win.studio.setLocked(modelData.id, !modelData.locked)
                            }
                            GButton { text: "\u2715"; Accessible.name: "Remove " + modelData.name; onClicked: win.studio.removeItem(modelData.id) }
                        }
                    }
                }
                Text {
                    visible: win.rightTab === "sources"
                    text: picker.kind === "" ? "Add source" : "Choose a target"
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontCaption
                }
                Flow {
                    visible: win.rightTab === "sources" && picker.kind === ""
                    Layout.fillWidth: true
                    spacing: Theme.space1
                    Repeater {
                        model: win.studio ? win.studio.sourceKinds : []
                        // Offered once the class has a complete workflow; the rest wait for their own target UI.
                        delegate: GButton {
                            required property var modelData
                            readonly property bool picks: modelData.key === "display" || modelData.key === "window" || modelData.key === "video_device"
                            readonly property bool offered: modelData.key === "color" || picks
                            text: modelData.key === "display" ? "Full screen" : modelData.key === "window" ? "Program window"
                                  : modelData.key === "video_device" ? "Camera" : modelData.label
                            enabled: modelData.available && offered
                            ToolTip.visible: hovered
                            ToolTip.text: !modelData.available ? modelData.reason
                                         : !offered ? "Target selection for this source class is not implemented yet."
                                         : picks ? "Choose what to capture. It is captured live; GetUp's own window can appear inside a full-screen capture."
                                         : "Adds a solid color"
                            onClicked: {
                                if (picks) picker.open(modelData.key)
                                else win.studio.addSource(modelData.key, modelData.label)
                            }
                        }
                    }
                }
                // Inline picker (not a popup: the native preview window would paint over an overlay).
                ColumnLayout {
                    id: picker
                    property string kind: ""
                    property var targets: []
                    visible: win.rightTab === "sources" && kind !== ""
                    Layout.fillWidth: true
                    spacing: Theme.space1
                    function open(k) { kind = k; refresh() }
                    function refresh() { targets = win.studio.targets(kind) }
                    RowLayout {
                        Layout.fillWidth: true
                        GButton { text: "Refresh"; onClicked: picker.refresh() }
                        GButton { text: "Cancel"; onClicked: picker.kind = "" }
                    }
                    Text {
                        visible: picker.targets.length === 0
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        color: Theme.textSecondary
                        font.pixelSize: Theme.fontCaption
                        text: picker.kind === "window" ? "No visible window found. Open the program (not minimized), then Refresh."
                            : picker.kind === "video_device" ? "No camera or capture device found. Connect it, then Refresh."
                            : "No display found."
                    }
                    Repeater {
                        model: picker.targets
                        delegate: GButton {
                            required property var modelData
                            Layout.fillWidth: true
                            text: modelData.label
                            Accessible.name: "Capture " + modelData.label
                            onClicked: { win.studio.addCapture(picker.kind, modelData.value, modelData.label); picker.kind = "" }
                        }
                    }
                }
            }
        }
    }
}
