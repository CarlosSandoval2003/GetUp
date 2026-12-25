import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Window
import QtQuick.Dialogs
import GetUp

Window {
    id: win
    width: 1280 // C++ sets the size and place before the window opens (StudioController::savedLayout)
    height: 720
    // The side panels and margins leave the center column the 370 px its mixer strips need, and the mixer scrolls when short, so the previews
    // and both command rows stay visible. 940 x 480 fits a 1080p screen at 200 %; larger text and controls need more.
    minimumWidth: 50 + leftLeast + rightLeast + centreLeast
    minimumHeight: 480 * Math.max(1, Theme.textScale, Theme.controlHeight / 32)
    readonly property int actionHeight: Theme.controlHeight + (height >= 760 ? 8 : 0) // Record, Go live and what goes with them
    readonly property int leftLeast: 220 * Theme.textScale
    readonly property int rightLeast: 300 * Theme.textScale
    readonly property int centreLeast: 370 * Theme.textScale
    visible: true
    title: [studio && studio.streaming.state === "live" ? "Streaming" : "", // the taskbar shows it when the window is minimized or covered
            studio && studio.recording.state === "recording" ? "Recording" : studio && studio.recording.state === "paused" ? "Recording paused" : "", "GetUp"].filter(s => s !== "").join(" - ")
    color: Theme.solid.canvas
    // Controls without a GetUp wrapper (tooltips, scroll bars, spin box) take their colours from here.
    palette {
        window: Theme.solid.surface; windowText: Theme.textPrimary
        base: Theme.solid.canvas; text: Theme.textPrimary
        button: Theme.solid.surfaceRaised; buttonText: Theme.textPrimary
        highlight: Theme.accent; highlightedText: Theme.accentOn
        toolTipBase: Theme.solid.surfaceRaised; toolTipText: Theme.textPrimary
        placeholderText: Theme.textTertiary
        light: Theme.solid.surfaceRaised; midlight: Theme.solid.surfaceSelected; mid: Theme.borderControl; dark: Theme.textSecondary
    }
    readonly property var look: studio ? studio.appearance : ({})
    readonly property var destinations: studio ? studio.destinations : []
    Binding { target: Theme; property: "dark"; value: win.look.theme === "light" ? false : win.look.theme === "dark" ? true : Qt.styleHints.colorScheme !== Qt.ColorScheme.Light }
    Binding { target: Theme; property: "highContrast"; value: win.look.highContrast === true || win.look.systemHighContrast === true }
    Binding { target: Theme; property: "reducedMotion"; value: win.look.reducedMotion === true || win.look.systemReducedMotion === true }
    Binding { target: Theme; property: "reducedTransparency"; value: win.look.reducedTransparency === true || win.look.systemReducedTransparency === true }
    Binding { target: Theme; property: "performance"; value: win.look.performance === true }
    // Not larger than what lets the smallest window fit this screen, title bar and taskbar included.
    Binding { target: Theme; property: "textScale"; value: Math.max(1, Math.min((Number(win.look.textScale) || win.look.systemTextScale || 100) / 100, 1.5, (Screen.width - 50) / 890, (Screen.height - 80) / 480)) }
    Binding { target: Theme; property: "density"; value: win.look.density === "roomy" && Screen.height < 650 ? "normal" : win.look.density || "normal" }
    Binding { target: Theme; property: "style"; value: win.look.style === "glass" && appContent.GraphicsInfo.api !== GraphicsInfo.Software ? "glass" : "solid" }
    Binding { target: Theme; property: "glassLevel"; value: win.look.glass || "normal" }
    // Set from C++ (main.cpp); null in the offscreen smoke test, which has no engine.
    property var studio: null
    // Layout kept between sessions (config/app.json). C++ sets these, x, y, width and height before the window opens.
    property real leftWidth: 220
    property real rightWidth: 300
    property bool maximized: false
    // What the side panels may share: the center column keeps what its mixer strips need, so in a small window they are narrower than chosen.
    readonly property real sideRoom: width - Theme.space3 * 4 - centreLeast
    readonly property real rightShown: Math.max(rightLeast, Math.min(rightWidth, sideRoom - leftLeast))
    readonly property real leftShown: Math.max(leftLeast, Math.min(leftWidth, sideRoom - rightShown))
    function keepLayout() {
        if (!studio || (visibility !== Window.Windowed && visibility !== Window.Maximized)) return
        maximized = visibility === Window.Maximized
        const l = { maximized: maximized, leftWidth: leftWidth, rightWidth: rightWidth, rightTab: rightTab, filesTab: filesTab }
        studio.setLayout(maximized ? l : Object.assign(l, { x: x, y: y, width: width, height: height })) // maximized: the size to go back to stays
    }
    function resetLayout() {
        leftWidth = 220
        rightWidth = 300
        showNormal()
        Object.assign(win, studio.centredPlace())
    }
    // Later, not at once: while maximizing, the size changes before `visibility` does.
    onXChanged: Qt.callLater(keepLayout)
    onYChanged: Qt.callLater(keepLayout)
    onWidthChanged: Qt.callLater(keepLayout)
    onHeightChanged: Qt.callLater(keepLayout)
    onVisibilityChanged: Qt.callLater(keepLayout)
    onLeftWidthChanged: Qt.callLater(keepLayout)
    onRightWidthChanged: Qt.callLater(keepLayout)
    onRightTabChanged: Qt.callLater(keepLayout)
    onFilesTabChanged: Qt.callLater(keepLayout)

    readonly property var saving: studio ? studio.saving : ({ state: "off", error: "" })
    readonly property string saveText: saving.error !== "" ? "Not saved" : saving.state === "off" ? "Not being saved" : saving.state === "pending" ? "Saving\u2026" : "Saved"

    // Closing asks first when it would end something or lose changes.
    property bool closeConfirmed: false
    onClosing: (close) => {
        if (!studio) return
        if (!closeConfirmed) {
            studio.saveNow()
            if (closeDialog.reasons.length > 0) {
                close.accepted = false
                if (visibility === Window.Minimized) visibility = maximized ? Window.Maximized : Window.Windowed // Windows hides a dialog with its window
                closeDialog.ask()
                return
            }
        }
        settings.close()
        studio.closeProjectors() // their windows would keep GetUp running
    }
    SettingsWindow {
        id: settings
        objectName: "settings"
        palette: win.palette
        studio: win.studio
        saveText: win.saveText
        onResetLayout: win.resetLayout()
        onRunSetup: { close(); setup.open() }
    }
    SetupWindow {
        id: setup
        objectName: "setup"
        palette: win.palette
        studio: win.studio
        onStreamWanted: settings.open("stream")
    }
    GoLiveDialog {
        id: goLiveDialog
        objectName: "goLiveDialog"
        studio: win.studio
        onConfigure: (id) => id === "" ? settings.open("stream") : settings.openDestination(id)
        onEncoderAsked: { settings.outputTab = "streaming"; settings.open("output") }
    }
    CloseDialog {
        id: closeDialog
        objectName: "closeDialog"
        studio: win.studio
        onConfirmed: { hide(); win.closeConfirmed = true; win.close() }
    }

    component Status: Text { // one entry of the status line. mark: a dot or a glyph, so that colour is not the only sign
        property string mark: ""
        property string said: "" // for a screen reader, when it changes: by itself, or by a global shortcut
        property bool started: false // what is so when GetUp opens is not news
        Component.onCompleted: Qt.callLater(() => started = true)
        onSaidChanged: say(said)
        function say(what) { if (started && what !== "") Accessible.announce(what) }
        height: win.actionHeight
        leftPadding: mark === "" ? 0 : mark === "dot" ? 14 : 20
        verticalAlignment: Text.AlignVCenter
        color: Theme.textSecondary
        font.pixelSize: Theme.fontControl
        font.weight: Font.DemiBold
        font.features: { "tnum": 1 }
        Accessible.role: Accessible.StaticText
        Accessible.name: text
        Rectangle { visible: parent.mark === "dot"; width: 8; height: 8; radius: 4; anchors.verticalCenter: parent.verticalCenter; color: parent.color }
        GIcon { visible: parent.mark !== "" && parent.mark !== "dot"; name: visible ? parent.mark : ""; color: parent.color; anchors.verticalCenter: parent.verticalCenter }
    }
    component Command: GButton { pill: true; implicitHeight: win.actionHeight }
    component SceneTool: GButton { flat: true; pill: true; Layout.fillWidth: true; Layout.fillHeight: true }
    component Banner: GPanel { // stays above the preview until its reason is gone
        id: banner
        property string text: ""
        property string action: ""
        property color edge: Theme.warning
        signal acted()
        visible: text !== ""
        implicitHeight: bannerRow.implicitHeight + Theme.space2 * 2
        radius: Theme.radiusMd
        border.width: 1
        border.color: edge
        RowLayout {
            id: bannerRow
            anchors.fill: parent
            anchors.margins: Theme.space2
            spacing: Theme.space2
            GAlert { Layout.fillWidth: true; color: Theme.textPrimary; text: banner.text }
            GButton { text: banner.action; onClicked: banner.acted() }
        }
    }
    // Right panel: the source list (with the add-source flow) or the inspector of the selected source.
    property string rightTab: "sources"
    FileDialog {
        id: sourceFile
        property string kind: "image"
        title: kind === "image" ? "Choose an image" : "Choose a video or audio file"
        nameFilters: kind === "image" ? ["Images (*.png *.jpg *.jpeg *.bmp *.gif *.webp *.tga *.jxr)", "All files (*)"]
                                      : ["Media (*.mp4 *.mkv *.mov *.avi *.webm *.flv *.ts *.mp3 *.wav *.ogg *.aac *.flac)", "All files (*)"]
        onAccepted: win.studio.addFileSource(kind, selectedFile.toString())
    }
    property string renaming: "" // id of the scene whose name is being edited: the scene buttons give way to a name field
    property bool managingLibrary: false // the scenes column shows collections/profiles instead of the scene list
    property string filesTab: "clips" // page of the Files tab: clips | convert
    function clock(sec) {
        const s = Math.floor(sec), p = n => (n < 10 ? "0" : "") + n
        return p(Math.floor(s / 3600)) + ":" + p(Math.floor(s / 60) % 60) + ":" + p(s % 60)
    }

    // The scene the lists and the preview edit: the one on air, or Preview in Studio Mode.
    function onAirScene() {
        if (studio) for (const s of studio.scenes) if (s.editing) return s
        return null
    }
    // Gives the keyboard to a row of a list, or to one of its buttons. Later, because a list that changed has not made its rows yet.
    function focusRow(list, index, part) {
        Qt.callLater(() => {
            const at = Math.max(0, Math.min(index, list.count - 1))
            list.positionViewAtIndex(at, ListView.Contain)
            const row = list.itemAtIndex(at)
            if (row) (part ? row[part] : row).forceActiveFocus(Qt.TabFocusReason)
        })
    }
    function moveScene(index, step) {
        studio.moveScene(studio.scenes[index].id, step)
        focusRow(sceneList, index + step)
    }
    function deleteScene(index) {
        studio.deleteScene(studio.scenes[index].id)
        focusRow(sceneList, index)
    }
    // The list has the source in front first, like the picture; studio.items starts with the one behind.
    function itemAt(row) { return studio && studio.items[studio.items.length - 1 - row] || { id: "", name: "", visible: true, locked: false } }
    function moveItem(row, step, part) { // step: -1 is one row up, to the front. part: the button that keeps the keyboard, null when it did not have it
        studio.moveItem(itemAt(row).id, -step)
        if (part !== null) focusRow(itemList, row + step, part)
    }
    function removeItem(row) {
        studio.removeItem(itemAt(row).id)
        focusRow(itemList, row)
    }
    // Qt 6.10 opens a ContextMenu with the right button only.
    function menuKey(e) { return e.key === Qt.Key_Menu || (e.key === Qt.Key_F10 && (e.modifiers & Qt.ShiftModifier)) }
    function openSceneMenu(row, over, x, y) {
        sceneMenu.row = row
        sceneMenu.scene = studio.scenes[row].id
        sceneMenu.popup(over, x, y)
    }
    function openItemMenu(row, over, x, y) {
        itemMenu.row = row
        itemMenu.item = itemAt(row)
        itemMenu.popup(over, x, y)
    }
    function toggleRecording() {
        if (!studio || !studio.engineReady) return
        const st = studio.recording.state
        if (st === "idle") studio.startRecording()
        else if (st !== "stopping" || studio.recording.stalled) studio.stopRecording()
    }
    // Window shortcuts. A focused text field keeps its own Ctrl+Z (it overrides the shortcut). Go live has no key on purpose:
    // a stray key must never start a broadcast. The Ctrl+Shift ones also work in the Settings window, and are listed in StudioHotkeys.cpp, so no global shortcut takes them away.
    Shortcut { objectName: "shortcutUndo"; sequences: [StandardKey.Undo]; enabled: win.studio !== null && win.studio.canUndo; onActivated: win.studio.undo() }
    Shortcut { objectName: "shortcutRedo"; sequences: [StandardKey.Redo, "Ctrl+Y"]; enabled: win.studio !== null && win.studio.canRedo; onActivated: win.studio.redo() }
    function toggleReplay() {
        if (!studio) return
        const st = studio.replay.state
        if (st === "idle") studio.startReplay()
        else if (st !== "stopping") studio.stopReplay()
    }
    Shortcut { objectName: "shortcutSaveReplay"; sequence: "Ctrl+Shift+S"; context: Qt.ApplicationShortcut; enabled: win.studio !== null && !closeDialog.visible && win.studio.replay.state === "buffering"; onActivated: win.studio.saveReplay() }
    readonly property var vertical: studio ? studio.vertical : ({ on: false, editing: false })
    readonly property bool bothFormats: vertical.on && studio.appearance.bothFormats !== false // seen side by side
    readonly property bool seesTall: vertical.on && (bothFormats || vertical.editing)
    readonly property bool seesWide: bothFormats || !vertical.editing
    readonly property real wideRatio: studio && studio.videoSettings.height > 0 ? studio.videoSettings.width / studio.videoSettings.height : 16 / 9
    readonly property bool previewOn: studio === null || studio.appearance.preview !== false
    function togglePause() {
        if (!studio) return
        const st = studio.recording.state
        if (st === "recording" || st === "paused") studio.setRecordingPaused(st === "recording")
    }
    Shortcut { objectName: "shortcutPause"; sequence: "Ctrl+Shift+P"; context: Qt.ApplicationShortcut; enabled: win.studio !== null && !closeDialog.visible; onActivated: win.togglePause() }
    Shortcut { objectName: "shortcutRecord"; sequence: "Ctrl+Shift+R"; context: Qt.ApplicationShortcut; enabled: win.studio !== null && !closeDialog.visible; onActivated: win.toggleRecording() }

    Rectangle {
        id: appContent
        anchors.fill: parent
        color: Theme.solid.canvas
        Component.onCompleted: Theme.backdrop = appContent
        GSheet { anchors.fill: parent; radius: 0; cover: 0 }
    GMenu {
        id: sceneMenu
        objectName: "sceneMenu"
        property int row: 0
        property string scene: ""
        GMenuItem { text: "Rename"; keys: "F2"; onTriggered: win.renaming = sceneMenu.scene }
        GMenuItem { text: "Copy"; onTriggered: win.studio.duplicateScene(sceneMenu.scene) }
        GMenuItem { text: "Show in its own window"; onTriggered: win.studio.openProjector(sceneMenu.scene) }
        GMenuItem { text: "Move up"; keys: "Alt+Up"; enabled: sceneMenu.row > 0; onTriggered: win.moveScene(sceneMenu.row, -1) }
        GMenuItem { text: "Move down"; keys: "Alt+Down"; enabled: sceneMenu.row < sceneList.count - 1; onTriggered: win.moveScene(sceneMenu.row, 1) }
        MenuSeparator { contentItem: Rectangle { implicitHeight: 1; color: Theme.borderSubtle } }
        GMenuItem { text: "Delete"; keys: "Del"; danger: true; enabled: sceneList.count > 1; onTriggered: win.deleteScene(sceneMenu.row) }
    }
    GMenu {
        id: itemMenu
        objectName: "itemMenu"
        property int row: 0
        property var item: ({ id: "", visible: true, locked: false })
        GMenuItem { text: "Open in the Inspector"; keys: "Enter"; onTriggered: { win.studio.selectItem(itemMenu.item.id); win.rightTab = "inspector" } }
        GMenuItem { text: itemMenu.item.visible ? "Hide" : "Show"; onTriggered: win.studio.setVisible(itemMenu.item.id, !itemMenu.item.visible) }
        GMenuItem { text: itemMenu.item.locked ? "Unlock" : "Lock"; onTriggered: win.studio.setLocked(itemMenu.item.id, !itemMenu.item.locked) }
        GMenuItem { text: "Fit to screen"; enabled: !itemMenu.item.locked; onTriggered: win.studio.arrange(itemMenu.item.id, "fit") }
        GMenuItem { text: "Center"; enabled: !itemMenu.item.locked; onTriggered: win.studio.arrange(itemMenu.item.id, "center") }
        GMenuItem { text: "Move up"; keys: "Alt+Up"; enabled: itemMenu.row > 0; onTriggered: win.moveItem(itemMenu.row, -1) }
        GMenuItem { text: "Move down"; keys: "Alt+Down"; enabled: itemMenu.row < itemList.count - 1; onTriggered: win.moveItem(itemMenu.row, 1) }
        MenuSeparator { contentItem: Rectangle { implicitHeight: 1; color: Theme.borderSubtle } }
        GMenuItem { text: "Remove"; keys: "Del"; danger: true; onTriggered: win.removeItem(itemMenu.row) }
    }
    GMenu {
        id: layoutMenu
        objectName: "layoutMenu"
        GMenuItem { objectName: "cameraAbove"; text: "Camera above, game below"; onTriggered: win.studio.arrangeVertical(objectName) }
        GMenuItem { objectName: "fullGame"; text: "Game in full, small camera"; onTriggered: win.studio.arrangeVertical(objectName) }
        GMenuItem { objectName: "wholeGame"; text: "Whole game, camera above"; onTriggered: win.studio.arrangeVertical(objectName) }
    }
    RowLayout {
        anchors.fill: parent
        anchors.margins: Theme.space3
        spacing: 0 // the dividers are the gaps

        // ---- scenes ----
        GPanel {
            Layout.preferredWidth: win.leftShown
            Layout.fillHeight: true
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: Theme.space3
                spacing: Theme.space2
                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        text: "Scenes"
                        color: Theme.textPrimary
                        font.pixelSize: Theme.fontGroupTitle
                        font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }
                    Text {
                        objectName: "saveState"
                        visible: win.studio !== null && win.studio.engineReady
                        text: win.saveText
                        color: win.saving.error !== "" ? Theme.danger : win.saving.state === "off" ? Theme.warning : Theme.textTertiary
                        font.pixelSize: Theme.fontCaption
                        Accessible.role: Accessible.StaticText
                        Accessible.name: "Scenes and settings: " + text
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space1
                    GCombo {
                        Layout.fillWidth: true
                        enabled: win.studio && win.studio.collections.length > 0
                        spokenName: "Scene collection"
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
                    model: win.studio ? win.studio.scenes.length : 0 // the rows stay while their data changes, and with them the keyboard focus
                    delegate: Rectangle {
                        required property int index
                        objectName: "sceneRow"
                        readonly property var modelData: win.studio && win.studio.scenes[index] || { id: "", name: "", program: false, preview: false, editing: false }
                        width: sceneList.width
                        height: Theme.controlHeight + Theme.space1
                        radius: Theme.radiusMd
                        color: modelData.editing ? Theme.surfaceSelected : sceneMouse.containsMouse ? Theme.surfaceRaised : "transparent"
                        border.width: activeFocus ? 2 : 0
                        border.color: Theme.accent
                        activeFocusOnTab: true
                        Keys.onReturnPressed: win.studio.selectScene(modelData.id)
                        Keys.onSpacePressed: win.studio.selectScene(modelData.id)
                        Keys.onPressed: (e) => {
                            const step = e.key === Qt.Key_Up ? -1 : e.key === Qt.Key_Down ? 1 : 0
                            if (e.key === Qt.Key_F2) win.renaming = modelData.id
                            else if (e.key === Qt.Key_Delete) { if (!e.isAutoRepeat) win.deleteScene(index) } // one press, one scene
                            else if (win.menuKey(e)) win.openSceneMenu(index, this, Theme.space3, height)
                            else if (step === 0) return
                            else if (!(e.modifiers & Qt.AltModifier)) win.focusRow(sceneList, index + step)
                            else if (index + step >= 0 && index + step < sceneList.count) win.moveScene(index, step)
                            e.accepted = true
                        }
                        ContextMenu.onRequested: (at) => win.openSceneMenu(index, this, at.x, at.y)
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.left: parent.left
                            anchors.right: liveTag.left
                            anchors.margins: Theme.space2 + 12
                            text: modelData.name
                            elide: Text.ElideRight
                            color: Theme.textPrimary
                            font.pixelSize: Theme.fontBody
                        }
                        Text {
                            id: liveTag
                            visible: modelData.program || modelData.preview
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.right: parent.right
                            anchors.margins: Theme.space2
                            text: modelData.program ? "On air" : "Preview"
                            color: Theme.textPrimary // danger/accent text fall under 4.5:1 on the selected row; the dot carries the colour
                            font.pixelSize: Theme.fontCaption
                            font.weight: Font.DemiBold
                        }
                        Rectangle {
                            visible: liveTag.visible
                            width: 8; height: 8; radius: 4
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.right: liveTag.left
                            anchors.rightMargin: Theme.space1
                            color: modelData.program ? Theme.danger : Theme.accent
                        }
                        MouseArea {
                            id: sceneMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: win.studio.selectScene(modelData.id)
                        }
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData.name + (modelData.program ? ", on air" : modelData.preview ? ", in preview" : "")
                        Accessible.checked: modelData.editing
                        Accessible.onPressAction: win.studio.selectScene(modelData.id)
                    }
                }
                RowLayout {
                    visible: !win.managingLibrary
                    Layout.fillWidth: true
                    spacing: Theme.space1
                    GButton {
                        Layout.fillWidth: true
                        glyph: "plus"
                        text: "Add scene"
                        onClicked: win.studio.addScene("Scene " + (win.studio.scenes.length + 1))
                    }
                }
                GGroup {
                    visible: !win.managingLibrary && win.renaming === ""
                    Layout.fillWidth: true
                    SceneTool {
                        glyph: "rename"
                        Accessible.name: "Rename scene"
                        enabled: win.onAirScene() !== null
                        onClicked: win.renaming = win.onAirScene().id
                    }
                    SceneTool {
                        glyph: "copy"
                        Accessible.name: "Copy scene"
                        enabled: win.studio && win.studio.scenes.length > 0
                        onClicked: win.studio.duplicateScene(win.onAirScene().id)
                    }
                    SceneTool {
                        glyph: "up"
                        Accessible.name: "Move scene up"
                        enabled: win.onAirScene() !== null && win.studio.scenes.length > 1 && win.studio.scenes[0].id !== win.onAirScene().id
                        onClicked: win.studio.moveScene(win.onAirScene().id, -1)
                    }
                    SceneTool {
                        glyph: "down"
                        Accessible.name: "Move scene down"
                        enabled: win.onAirScene() !== null && win.studio.scenes.length > 1 && win.studio.scenes[win.studio.scenes.length - 1].id !== win.onAirScene().id
                        onClicked: win.studio.moveScene(win.onAirScene().id, 1)
                    }
                    SceneTool {
                        glyph: "trash"
                        danger: true
                        Accessible.name: "Delete scene"
                        enabled: win.studio && win.studio.scenes.length > 1
                        onClicked: win.studio.deleteScene(win.onAirScene().id)
                    }
                }
                RowLayout { // projectors: separate windows (F11 inside one toggles fullscreen)
                    visible: !win.managingLibrary && win.renaming === ""
                    Layout.fillWidth: true
                    spacing: Theme.space1
                    GButton {
                        Layout.fillWidth: true
                        compact: true
                        text: "Show program"
                        enabled: win.studio !== null && win.studio.engineReady
                        Accessible.description: "Opens the program in its own window; F11 in that window toggles fullscreen"
                        onClicked: win.studio.openProjector("")
                    }
                    GButton {
                        Layout.fillWidth: true
                        compact: true
                        text: "Show scene"
                        enabled: win.onAirScene() !== null
                        Accessible.description: "Opens the selected scene in its own window; F11 in that window toggles fullscreen"
                        onClicked: win.studio.openProjector(win.onAirScene().id)
                    }
                }
                GField {
                    id: sceneName
                    objectName: "sceneName"
                    readonly property var scene: win.studio && win.studio.scenes.find(s => s.id === win.renaming) || null
                    onSceneChanged: if (!scene) win.renaming = "" // it was deleted meanwhile
                    visible: !win.managingLibrary && win.renaming !== ""
                    Layout.fillWidth: true
                    label: "Scene name"
                    value: scene ? scene.name : ""
                    onCommitted: (v) => win.studio.renameScene(win.renaming, v)
                    onFinished: {
                        const at = win.studio.scenes.findIndex(s => s.id === win.renaming)
                        win.renaming = ""
                        Qt.callLater(() => { if (!win.activeFocusItem || win.activeFocusItem === win.contentItem) win.focusRow(sceneList, at) }) // not if the user went elsewhere
                    }
                    onVisibleChanged: if (visible) focusEntry()
                }
            }
        }

        PaneHandle {
            objectName: "leftHandle"
            Layout.fillHeight: true
            label: "Scenes panel"
            value: win.leftShown
            from: win.leftLeast
            to: win.sideRoom - win.rightShown
            onMoved: (v) => win.leftWidth = v
        }

        // ---- preview ----
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.space2

            Banner { // what loading the saved setup did (crash recovery, left-out sources)
                Layout.fillWidth: true
                text: win.studio ? win.studio.notice : ""
                action: "Dismiss"
                onActed: win.studio.dismissNotice()
            }
            Banner {
                Layout.fillWidth: true
                text: win.studio && win.studio.saving.error !== "" ? "Your latest changes are not saved: " + win.studio.saving.error : ""
                action: "Try again"
                edge: Theme.danger
                onActed: win.studio.saveNow()
            }
            Text {
                objectName: "verticalNote"
                readonly property bool alike: win.wideRatio < 1
                visible: win.vertical.on
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: alike ? "Your horizontal format is " + win.studio.videoSettings.width + "x" + win.studio.videoSettings.height + ", so both are vertical. Choose a wide size in Settings, Video."
                            : win.studio ? win.studio.streamPlan.formatsText : ""
                color: alike ? Theme.warning : Theme.textSecondary
                font.pixelSize: Theme.fontCaption
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
            RowLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 70 // the mixer below scrolls before the preview disappears
                spacing: Theme.space2
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredWidth: 100 // equal shares with the program column
                    spacing: Theme.space1
                    Text {
                        visible: win.studio !== null && win.studio.studioMode
                        text: "Preview"
                        color: Theme.accent
                        font.pixelSize: Theme.fontCaption
                        font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                        Accessible.name: "Preview: the scene being edited"
                    }
                PicturePair {
                    id: previewFrame
                    name: "preview"
                    readonly property bool empty: win.studio !== null && win.studio.engineReady && win.studio.items.length === 0
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    live: win.studio !== null && win.studio.engineReady && !empty && win.previewOn
                    wide: win.seesWide
                    tall: win.seesTall
                    ratio: win.wideRatio
                    edited: win.vertical.editing ? "vertical" : "horizontal"
                    onMenuRequested: (over, x, y) => { // the click before it selected what is under the pointer
                        const at = win.studio.items.findIndex(i => i.id === win.studio.selection.id)
                        if (at >= 0) win.openItemMenu(win.studio.items.length - 1 - at, over, x, y)
                    }
                    ColumnLayout {
                        objectName: "emptyScene"
                        visible: previewFrame.empty
                        anchors.centerIn: parent
                        width: Math.min(parent.width - Theme.space3 * 2, 420)
                        spacing: Theme.space2
                        Text {
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideRight
                            text: "This scene has no sources"
                            color: Theme.textPrimary
                            font.pixelSize: Theme.fontBody
                            font.weight: Font.DemiBold
                            Accessible.role: Accessible.Heading
                            Accessible.name: text
                        }
                        Text {
                            visible: previewFrame.height > 130
                            Layout.fillWidth: true
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.WordWrap
                            text: "It stays black until you add one. Images, videos and text are under Sources."
                            color: Theme.textSecondary
                            font.pixelSize: Theme.fontCaption
                            Accessible.role: Accessible.StaticText
                            Accessible.name: text
                        }
                        RowLayout {
                            Layout.alignment: Qt.AlignHCenter
                            spacing: Theme.space2
                            Repeater {
                                model: [{ kind: "display", label: "Full screen" }, { kind: "window", label: "Program window" }, { kind: "video_device", label: "Camera" }]
                                delegate: GButton {
                                    required property var modelData
                                    objectName: "emptyAdd-" + modelData.kind
                                    pill: true
                                    text: modelData.label
                                    enabled: previewFrame.empty && win.studio.sourceKinds.some(k => k.key === modelData.kind && k.available)
                                    Accessible.name: "Add source: " + modelData.label
                                    onClicked: { win.rightTab = "sources"; picker.open(modelData.kind); pickerRefresh.forceActiveFocus(focusReason) }
                                }
                            }
                        }
                    }
                    Text {
                        objectName: "previewOff"
                        anchors.centerIn: parent
                        visible: win.studio !== null && win.studio.engineReady && !previewFrame.empty && !win.previewOn
                        width: Math.min(parent.width - Theme.space3 * 2, 420)
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        color: Theme.textSecondary
                        font.pixelSize: Theme.fontBody
                        text: "The preview is off. Streams and recordings go on as before."
                        Accessible.role: Accessible.StaticText
                        Accessible.name: text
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

                }
                ColumnLayout {
                    visible: win.studio !== null && win.studio.studioMode
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredWidth: 100
                    spacing: Theme.space1
                    Text {
                        text: "Program"
                        color: Theme.danger
                        font.pixelSize: Theme.fontCaption
                        font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                        Accessible.name: "Program: what is on air"
                    }
                    PicturePair {
                        name: "program"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        live: win.studio !== null && win.studio.engineReady && win.studio.studioMode && win.previewOn
                        wide: win.seesWide
                        tall: win.seesTall
                        ratio: win.wideRatio
                    }
                }
            }

            Flow { // transitions and Studio Mode; wraps instead of pushing the side panels out of the window
                Layout.fillWidth: true
                spacing: Theme.space2
                GButton {
                    text: "Studio Mode"
                    pill: true
                    glyph: "studio"
                    checkable: true
                    checked: win.studio !== null && win.studio.studioMode
                    selected: checked
                    enabled: win.studio !== null && win.studio.engineReady
                    Accessible.name: "Studio Mode"
                    Accessible.checkable: true
                    Accessible.checked: checked
                    onClicked: win.studio.setStudioMode(!win.studio.studioMode)
                }
                GButton {
                    objectName: "verticalToggle"
                    text: "Vertical format"
                    pill: true
                    glyph: "phone"
                    checkable: true
                    checked: win.vertical.on
                    selected: checked
                    enabled: win.studio !== null && win.studio.engineReady
                    Accessible.checkable: true
                    Accessible.checked: checked
                    Accessible.description: "The same sources in a tall picture, arranged in their own way. Turning it off keeps the arrangement"
                    onClicked: win.studio.setVertical(!win.vertical.on)
                }
                GSegments {
                    objectName: "formatTabs"
                    visible: win.vertical.on
                    model: [{ key: "horizontal", label: "Horizontal", name: "Edit the horizontal format" }, { key: "vertical", label: "Vertical", name: "Edit the vertical format" }]
                    current: win.vertical.editing ? "vertical" : "horizontal"
                    onPicked: (key) => win.studio.editVertical(key === "vertical")
                }
                GButton {
                    objectName: "bothButton"
                    visible: win.vertical.on
                    text: "Show both"
                    checkable: true
                    checked: win.bothFormats
                    selected: checked
                    Accessible.checkable: true
                    Accessible.checked: checked
                    Accessible.description: "The horizontal and the vertical picture side by side. A click on one of them edits it"
                    onClicked: win.studio.setAppearance("bothFormats", !win.bothFormats)
                }
                GButton {
                    objectName: "layoutButton"
                    visible: win.seesTall
                    text: "Layout"
                    glyph: "chevron"
                    Accessible.name: "Layout of the vertical format"
                    Accessible.description: "Ready-made arrangements for this scene"
                    onClicked: layoutMenu.popup(this, 0, height)
                }
                GButton {
                    objectName: "zonesButton"
                    visible: win.seesTall
                    text: "TikTok zones"
                    checkable: true
                    checked: win.studio !== null && win.studio.appearance.tiktokZones === true
                    selected: checked
                    Accessible.checkable: true
                    Accessible.checked: checked
                    Accessible.description: "Shades about where TikTok puts the channel name and the chat. Only here, never in the video"
                    onClicked: win.studio.setAppearance("tiktokZones", !win.studio.appearance.tiktokZones)
                }
                GButton {
                    objectName: "previewToggle"
                    glyph: win.previewOn ? "eye" : "eyeOff"
                    enabled: win.studio !== null && win.studio.engineReady
                    Accessible.name: win.previewOn ? "Turn the preview off" : "Turn the preview on"
                    Accessible.description: "Saves work for the graphics card. Streams and recordings go on"
                    onClicked: win.studio.setAppearance("preview", !win.previewOn)
                }
                GCombo {
                    width: 170 * Theme.textScale
                    spokenName: "Transition"
                    enabled: win.studio !== null && win.studio.engineReady
                    model: win.studio ? win.studio.transitionTypes.map(t => ({ label: t.name, value: t.id })) : []
                    current: win.studio ? win.studio.transition.type : ""
                    onPicked: (v) => win.studio.setTransition(v, -1)
                }
                GButton {
                    id: transitionOptions
                    objectName: "transitionOptions"
                    visible: win.studio !== null && !win.studio.transition.cut
                    glyph: "advanced"
                    Accessible.name: "Transition options"
                    Accessible.description: "Settings of this transition, such as direction or stinger file"
                    onClicked: { transitionPopup.props = win.studio.transitionProperties(); transitionPopup.open() }
                }
                Popup {
                    id: transitionPopup
                    objectName: "transitionPopup"
                    property var props: []
                    parent: Overlay.overlay
                    x: parent.width - width - Theme.space3 // over the side panel: the native preview paints over QML
                    y: Theme.space3
                    width: 300 * Theme.textScale
                    padding: Theme.space3
                    modal: true
                    focus: true
                    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                    background: GGlass {}
                    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.motionPopup; easing.type: Easing.OutCubic } }
                    contentItem: ColumnLayout {
                        spacing: Theme.space2
                        Text { text: "Transition options"; color: Theme.textPrimary; font.pixelSize: Theme.fontBody; font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
                        PropertyEditor {
                            Layout.fillWidth: true
                            emptyText: "This transition has no options."
                            props: transitionPopup.props
                            onEdited: (name, value) => { win.studio.setTransitionProperty(name, String(value)); transitionPopup.props = win.studio.transitionProperties() }
                        }
                        GButton { Layout.alignment: Qt.AlignRight; text: "Close"; onClicked: transitionPopup.close() }
                    }
                }
                GField {
                    visible: win.studio !== null && !win.studio.transition.cut
                    width: x0 + 70 * Theme.textScale
                    readonly property real x0: labelWidth + Theme.space3
                    labelWidth: 88 * Theme.textScale
                    label: "Duration"
                    unit: "ms"
                    spokenName: "Transition duration in milliseconds"
                    numeric: true
                    from: 50; to: 20000; stepSize: 50
                    value: win.studio ? win.studio.transition.durationMs : 300
                    onCommitted: (v) => win.studio.setTransition("", v)
                }
                GButton {
                    readonly property string st: win.studio ? win.studio.virtualCam.state : "idle"
                    enabled: win.studio !== null && win.studio.engineReady && st !== "stopping"
                    selected: st === "running"
                    pill: true
                    glyph: "camera"
                    text: st === "idle" ? "Start virtual camera" : "Stop virtual camera"
                    Accessible.description: "Shows the program as a webcam called by its Windows name in Zoom, browsers and other programs"
                    onClicked: st === "idle" ? win.studio.startVirtualCam() : win.studio.stopVirtualCam()
                }
                GButton {
                    visible: win.studio !== null && win.studio.studioMode
                    primary: true
                    glyph: "swap"
                    text: "Transition"
                    Accessible.name: "Transition: send Preview to Program"
                    onClicked: win.studio.transitionToProgram()
                }
            }

            Flickable { // the mixer keeps its natural height when there is room and scrolls when the window is short
                id: mixerScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: Layout.maximumHeight
                // A tall picture needs the height more: with the vertical format on, the mixer scrolls sooner.
                Layout.maximumHeight: win.vertical.on ? Math.min(mixer.implicitHeight, win.height * 0.35 - 90) : mixer.implicitHeight
                Layout.minimumHeight: 0 // the first to go: with everything running in the smallest window the stop buttons need its place
                contentWidth: width
                contentHeight: mixer.implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar { Accessible.ignored: true }
                AudioMixer {
                    id: mixer
                    width: mixerScroll.width
                    studio: win.studio
                    onChooseDevice: settings.open("audio")
                }
            }

            Flow { // the command row: statuses and stop buttons must stay reachable at any width, so it wraps
                Layout.fillWidth: true
                spacing: Theme.space2
                GGroup {
                    implicitHeight: win.actionHeight
                    GButton {
                        flat: true
                        glyph: "undo"
                        Accessible.name: "Undo"
                        implicitWidth: 44
                        Layout.fillHeight: true
                        enabled: win.studio && win.studio.canUndo
                        onClicked: win.studio.undo()
                    }
                    GButton {
                        flat: true
                        glyph: "redo"
                        Accessible.name: "Redo"
                        implicitWidth: 44
                        Layout.fillHeight: true
                        enabled: win.studio && win.studio.canRedo
                        onClicked: win.studio.redo()
                    }
                }
                GAlert {
                    visible: text !== ""
                    width: Math.min(implicitWidth, parent.width)
                    height: win.actionHeight
                    verticalAlignment: Text.AlignVCenter
                    wrapMode: Text.NoWrap
                    elide: Text.ElideRight
                    color: Theme.warning
                    text: win.studio ? win.studio.message : ""
                }
                Status {
                    // Whether GetUp hears the microphone: always here, because the mixer can be scrolled away.
                    objectName: "micStatus"
                    readonly property var mic: win.studio && win.studio.audio.mic ? win.studio.audio.mic : null
                    readonly property bool deaf: mic !== null && win.studio.audioLevels.mic !== undefined && !win.studio.audioLevels.mic.receiving
                    readonly property bool leftOut: mic !== null && (mic.monitor === "only" || (mic.tracks & win.studio.recordingSettings.tracks) === 0)
                    readonly property bool on: mic !== null && mic.state === "present" && !mic.muted
                    visible: mic !== null
                    mark: on ? "mic" : "micOff"
                    color: !visible || mic.state === "off" ? Theme.textSecondary : on && !deaf && !leftOut ? Theme.textPrimary : Theme.warning
                    text: !visible ? "" : mic.state === "off" ? "Mic off" : mic.state === "missing" ? "Mic not found" : mic.muted ? "Mic muted"
                        : deaf ? "Mic on, no sound arrives" : leftOut ? "Mic on, not in the recording" : "Mic on"
                    said: text
                }
                Status {
                    // Status of the output: always visible, because a recording must never run unnoticed.
                    readonly property var rec: win.studio ? win.studio.recording : ({ state: "idle" })
                    objectName: "recordStatus"
                    visible: rec.state !== "idle"
                    mark: rec.state === "recording" ? "dot" : ""
                    color: rec.state === "recording" ? Theme.danger : rec.state === "paused" ? Theme.warning : Theme.textSecondary
                    said: ({ recording: "Recording", paused: "Recording paused", idle: "Recording stopped" })[rec.state] || ""
                    text: (rec.state === "recording" ? "REC " : rec.state === "paused" ? "PAUSED " : rec.state === "starting" ? "Starting " : "Finishing ") +
                          win.clock(rec.seconds) + "  " + (rec.bytes / 1048576).toFixed(1) + " MB" +
                          (rec.dropped > 0 ? "  dropped " + rec.dropped : "") +
                          (rec.lowSpace ? "  low disk: " + (rec.freeBytes / 1073741824).toFixed(1) + " GB free" : "")
                }
                Status {
                    readonly property var rb: win.studio ? win.studio.replay : ({ state: "idle" })
                    readonly property int full: win.studio ? win.studio.recordingSettings.replaySeconds : 0
                    visible: rb.state !== "idle"
                    said: rb.state === "idle" ? "Replay off" : rb.state !== "buffering" ? "" : rb.saved > 0 ? "Replay saved, " + rb.saved + " in all" : "Replay on"
                    text: (rb.state === "buffering" ? (rb.buffered < full ? "REPLAY " + Math.floor(rb.buffered) + " of " : "REPLAY ready, ") + full + " s"
                                                    : rb.state === "starting" ? "Replay starting" : "Replay ending") +
                          (rb.saving ? "  saving\u2026" : rb.saved > 0 ? "  saved " + rb.saved + ", last " + Math.round(rb.lastSeconds) + " s" : "")
                }
                Status { // the streams that are fine share one entry, with the time of the longest
                    objectName: "streamStatus"
                    readonly property var live: win.destinations.filter(d => d.state === "live")
                    readonly property string names: live.map(d => d.name).join(", ")
                    readonly property int dropped: live.reduce((sum, d) => sum + d.dropped, 0)
                    readonly property bool alone: win.destinations.length === 1
                    visible: live.length > 0
                    mark: "dot"
                    color: Theme.danger
                    width: Math.min(implicitWidth, parent.width)
                    elide: Text.ElideRight
                    text: !visible ? "" : live.reduce((a, b) => b.seconds > a.seconds ? b : a).text + (alone ? "  " + Math.round(live[0].kbps) + " kbps" : " to " + names) + (dropped > 0 ? "  dropped " + dropped : "")
                        + (win.studio.streamPlan.overloaded ? "  skipped " + win.studio.streamPlan.skipped : "") // dropped: the connection; skipped: this computer
                    Accessible.name: alone ? text + " to " + names : text
                }
                Repeater { // and each of the others has its own: one that drops must not hide behind them
                    model: win.destinations.length
                    delegate: Status {
                        required property int index
                        readonly property var str: win.destinations[index] || ({ state: "idle", name: "", text: "" })
                        objectName: "streamStatus"
                        visible: str.state !== "idle" && str.state !== "live"
                        readonly property string step: str.state + str.outcome // not `said`: another name for one that failed is not news
                        onStepChanged: say(({ connecting: "Connecting to " + str.name, live: "Sending to " + str.name, reconnecting: "The connection to " + str.name + " dropped. Trying again",
                                              idle: str.outcome === "failed" ? "The stream to " + str.name + " failed" : str.outcome === "ended" ? "The stream to " + str.name + " ended" : "" })[str.state] || "")
                        color: Theme.warning
                        width: Math.min(implicitWidth, parent ? parent.width : implicitWidth)
                        elide: Text.ElideRight
                        text: (win.destinations.length > 1 ? str.name + ": " : "") + str.text
                    }
                }
                Command { // stays until the next stream, because the message goes away with the next action
                    objectName: "streamFailed"
                    readonly property var failed: win.destinations.filter(d => d.outcome === "failed")
                    visible: failed.length > 0
                    danger: true
                    width: Math.min(implicitWidth, parent.width)
                    text: (failed.length > 1 ? failed.length + " streams failed" : win.destinations.length > 1 && failed.length > 0 ? failed[0].name + " failed" : "Stream failed") + ": see why"
                    onClicked: settings.openDestination(failed[0].id)
                }
                Command {
                    readonly property string st: win.studio ? win.studio.replay.state : "idle"
                    enabled: win.studio !== null && win.studio.engineReady && st !== "stopping"
                    glyph: st === "idle" ? "replay" : "stop"
                    text: st === "idle" ? "Start replay" : "Stop replay"
                    Accessible.description: "Keeps the last seconds of the program in memory so they can be saved"
                    onClicked: win.toggleReplay()
                }
                Command {
                    visible: win.studio !== null && win.studio.replay.state !== "idle"
                    glyph: "output"
                    enabled: win.studio !== null && win.studio.replay.state === "buffering" && !win.studio.replay.saving
                    text: "Save replay"
                    Accessible.description: "Shortcut Ctrl+Shift+S"
                    onClicked: win.studio.saveReplay()
                }
                Command {
                    glyph: st === "idle" ? "stream" : "stop"
                    readonly property string st: win.studio ? win.studio.streaming.state : "idle"
                    enabled: win.studio !== null && win.studio.engineReady && st !== "stopping"
                    // How many it puts on the air, before it does.
                    readonly property var ticked: win.destinations.filter(d => d.enabled)
                    readonly property var chosen: ticked.map(d => d.name)
                    readonly property bool several: win.destinations.length > 1
                    objectName: "goLive"
                    width: Math.min(implicitWidth, parent.width)
                    text: st !== "idle" ? (win.destinations.filter(d => d.state !== "idle").length > 1 ? "Stop all streams" : "Stop stream")
                        : ticked.length === 1 && ticked[0].test ? "Send a test to Twitch"
                        : !several || chosen.length === 0 ? "Go live" : "Go live on " + (chosen.length === 1 ? chosen[0] : chosen.length)
                    danger: st !== "idle"
                    busy: st === "connecting" || st === "reconnecting" || st === "stopping"
                    Accessible.description: st !== "idle" ? "Stops sending to " + win.studio.streaming.host
                        : win.studio && (several ? chosen.length > 0 : win.studio.streamSettings.destination !== "") ? "Starts sending video and audio to " + chosen.join(", ") : "Choose where to stream in Settings, Stream first"
                    onClicked: st !== "idle" ? win.studio.stopStreaming() : goLiveDialog.needed ? goLiveDialog.ask() : win.studio.startStreaming()
                }
                Command { // to start and stop them one by one
                    objectName: "openDestinations"
                    visible: win.destinations.length > 1
                    glyph: "advanced"
                    text: parent.width > 450 ? "Destinations" : "" // in the smallest window its word would take a row from the preview
                    Accessible.name: "Destinations"
                    onClicked: settings.open("stream")
                }
                Command {
                    glyph: st === "paused" ? "play" : "pause"
                    objectName: "pauseButton"
                    readonly property string st: win.studio ? win.studio.recording.state : "idle"
                    visible: (st === "recording" || st === "paused") && win.studio.recording.canPause
                    selected: st === "paused"
                    text: st === "paused" ? "Resume recording" : "Pause recording"
                    Accessible.description: "Shortcut Ctrl+Shift+P"
                    onClicked: win.togglePause()
                }
                Command {
                    glyph: st === "idle" ? "record" : "stop"
                    objectName: "recordButton"
                    readonly property string st: win.studio ? win.studio.recording.state : "idle"
                    readonly property bool stalled: win.studio !== null && win.studio.recording.stalled === true
                    primary: st === "idle"
                    danger: st !== "idle"
                    busy: st === "starting" || (st === "stopping" && !stalled)
                    enabled: win.studio !== null && win.studio.engineReady && (st !== "stopping" || stalled)
                    text: st === "idle" ? "Record" : stalled ? "Force stop" : "Stop recording"
                    Accessible.description: stalled ? "Finishing is taking too long. Forcing it can leave a damaged file." : "Shortcut Ctrl+Shift+R"
                    onClicked: win.toggleRecording()
                }
                Command {
                    objectName: "openSettings"
                    glyph: "settings"
                    Accessible.name: "Settings"
                    onClicked: settings.open("")
                }
            }
            StatsStrip {
                objectName: "statsStrip"
                visible: win.height >= 600 || losing // a short window needs the line for the preview
                Layout.fillWidth: true
                Layout.preferredHeight: height
                studio: win.studio
            }
        }

        PaneHandle {
            objectName: "rightHandle"
            Layout.fillHeight: true
            side: -1
            label: "Sources and files panel"
            value: win.rightShown
            from: win.rightLeast
            to: win.sideRoom - win.leftShown
            onMoved: (v) => win.rightWidth = v
        }

        // ---- items of the on-air scene ----
        GPanel {
            Layout.preferredWidth: win.rightShown
            Layout.fillHeight: true
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: Theme.space3
                spacing: Theme.space2
                Text {
                    text: win.rightTab === "sources" ? "Sources in this scene" : win.rightTab === "inspector" ? "Inspector" : win.rightTab === "audio" ? "Audio properties" : win.filesTab === "clips" ? "Saved replays" : "Convert to MP4"
                    color: Theme.textPrimary
                    font.pixelSize: Theme.fontGroupTitle
                    font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }
                GSegments {
                    objectName: "rightTabs"
                    Layout.fillWidth: true
                    model: [{ key: "sources", label: "Sources" }, { key: "inspector", label: "Inspector" }, { key: "audio", label: "Audio" }, { key: "files", label: "Files" }]
                    current: win.rightTab
                    onPicked: (key) => win.rightTab = key
                }
                AudioPanel {
                    visible: win.rightTab === "audio"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    studio: win.studio
                }
                GSegments {
                    id: filesTabs
                    visible: win.rightTab === "files"
                    Layout.fillWidth: true
                    model: [{ key: "clips", label: "Replays" }, { key: "convert", label: "Convert" }]
                    current: win.filesTab
                    onPicked: (key) => win.filesTab = key
                }
                ClipsPanel {
                    visible: win.rightTab === "files" && win.filesTab === "clips"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    studio: win.studio
                    onConverting: { win.filesTab = "convert"; filesTabs.focusOn("convert") } // its progress is there
                }
                ConvertPanel {
                    visible: win.rightTab === "files" && win.filesTab === "convert"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    studio: win.studio
                }
                Inspector {
                    objectName: "inspector"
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
                    model: win.studio ? win.studio.items.length : 0 // like the scenes
                    delegate: Rectangle {
                        id: itemRow
                        required property int index
                        objectName: "itemRow"
                        readonly property var modelData: win.itemAt(index)
                        readonly property alias up: upButton
                        readonly property alias down: downButton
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
                        Keys.onPressed: (e) => {
                            const step = e.key === Qt.Key_Up ? -1 : e.key === Qt.Key_Down ? 1 : 0
                            if (e.key === Qt.Key_Delete) { if (!e.isAutoRepeat) win.removeItem(index) }
                            else if (win.menuKey(e)) win.openItemMenu(index, this, Theme.space3, height)
                            else if (step === 0) return
                            else if (!(e.modifiers & Qt.AltModifier)) win.focusRow(itemList, index + step)
                            else if (index + step >= 0 && index + step < itemList.count) win.moveItem(index, step)
                            e.accepted = true
                        }
                        ContextMenu.onRequested: (at) => win.openItemMenu(index, this, at.x, at.y)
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
                            GButton { id: upButton; flat: true; glyph: "up"; enabled: itemRow.index > 0; Accessible.name: "Move " + modelData.name + " up"; onClicked: win.moveItem(itemRow.index, -1, !visualFocus ? null : itemRow.index > 1 ? "up" : "") }
                            GButton { id: downButton; flat: true; glyph: "down"; enabled: itemRow.index < itemList.count - 1; Accessible.name: "Move " + modelData.name + " down"; onClicked: win.moveItem(itemRow.index, 1, !visualFocus ? null : itemRow.index < itemList.count - 2 ? "down" : "") }
                            GButton {
                                flat: true
                                glyph: modelData.visible ? "eye" : "eyeOff"
                                Accessible.name: (modelData.visible ? "Hide " : "Show ") + modelData.name
                                onClicked: win.studio.setVisible(modelData.id, !modelData.visible)
                            }
                            GButton {
                                flat: true
                                glyph: modelData.locked ? "lock" : "unlock"
                                selected: modelData.locked
                                Accessible.name: (modelData.locked ? "Unlock " : "Lock ") + modelData.name
                                onClicked: win.studio.setLocked(modelData.id, !modelData.locked)
                            }
                            GButton { flat: true; glyph: "close"; danger: true; Accessible.name: "Remove " + modelData.name; onClicked: visualFocus ? win.removeItem(itemRow.index) : win.studio.removeItem(modelData.id) }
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
                            readonly property bool picks: modelData.key === "display" || modelData.key === "window" || modelData.key === "video_device" || modelData.key === "game"
                            readonly property bool files: modelData.key === "image" || modelData.key === "media"
                            readonly property bool offered: modelData.key === "color" || modelData.key === "text" || picks || files
                            compact: true
                            glyph: ({ display: "video", window: "window", video_device: "camera", game: "game", image: "image", media: "media", text: "text", color: "color" })[modelData.key] || "plus"
                            text: modelData.key === "display" ? "Full screen" : modelData.key === "window" ? "Program window"
                                  : modelData.key === "video_device" ? "Camera" : modelData.label
                            enabled: modelData.available && offered
                            ToolTip.visible: hovered
                            ToolTip.text: !modelData.available ? modelData.reason
                                         : !offered ? "Target selection for this source class is not implemented yet."
                                         : picks ? (modelData.key === "game" ? "Choose the running game. It must run on the same GPU as GetUp (Settings > Advanced > Graphics adapter)." : "Choose what to capture. It is captured live; GetUp's own window can appear inside a full-screen capture.")
                                         : files ? "Choose a file on this computer"
                                         : modelData.key === "text" ? "Adds text; edit the words, font and colour in the Inspector"
                                         : "Adds a solid color"
                            onClicked: {
                                if (picks) picker.open(modelData.key)
                                else if (files) { sourceFile.kind = modelData.key; sourceFile.open() }
                                else win.studio.addSource(modelData.key, modelData.label)
                            }
                        }
                    }
                }
                // Inline picker (not a popup: the native preview window would paint over an overlay).
                ColumnLayout {
                    id: picker
                    objectName: "picker"
                    property string kind: ""
                    property var targets: []
                    visible: win.rightTab === "sources" && kind !== ""
                    Layout.fillWidth: true
                    spacing: Theme.space1
                    function open(k) { kind = k; refresh() }
                    function refresh() { targets = win.studio.targets(kind) }
                    RowLayout {
                        Layout.fillWidth: true
                        GButton { id: pickerRefresh; text: "Refresh"; onClicked: picker.refresh() }
                        GButton { text: "Cancel"; onClicked: picker.kind = "" }
                    }
                    Text {
                        visible: picker.targets.length === 0
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        color: Theme.textSecondary
                        font.pixelSize: Theme.fontCaption
                        text: picker.kind === "window" ? "No visible window found. Open the program (not minimized), then Refresh."
                            : picker.kind === "game" ? "No game window found. Start the game, then Refresh."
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
}
