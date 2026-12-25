import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import GetUp

// Every setting, on the pages and in the groups OBS users know (docs/obs-reference). What belongs to one scene, source or input stays
// in the main window. A window of its own, because the native preview paints over anything drawn inside the main one, and not modal:
// Go live, Record and the meters stay in reach.
Window {
    id: root
    property var studio: null
    property string saveText: ""
    property string page: "appearance"
    property alias outputTab: output.tab
    signal resetLayout()
    signal runSetup()
    function openDestination(id) { open("stream"); stream.choose(id) }
    readonly property var pages: [
        { key: "appearance", label: "Appearance" }, { key: "stream", label: "Stream" }, { key: "output", label: "Output" }, { key: "audio", label: "Audio" },
        { key: "video", label: "Video" }, { key: "hotkeys", label: "Hotkeys" }, { key: "accessibility", label: "Accessibility" }, { key: "advanced", label: "Advanced" }]
    function open(key) {
        query.text = ""
        if (key) page = key
        if (!visible) { // over the middle of the main window, with its title bar and its bottom on the screen
            const main = transientParent, left = main.Screen.virtualX, top = main.Screen.virtualY
            height = Math.min(height, main.Screen.height - 80)
            x = Math.max(left, Math.min(main.x + (main.width - width) / 2, left + main.Screen.width - width))
            y = Math.max(top + 32, Math.min(main.y + (main.height - height) / 2, top + main.Screen.height - height - 48))
        }
        show()
        raise()
        requestActivate()
        nav.forceActiveFocus(Qt.TabFocusReason)
    }

    // The search reads the pages themselves, so there is no second list of the settings to keep. Only what a page shows now is found.
    property var found: [] // what there is to search, while something is typed
    readonly property bool searching: found.length > 0
    readonly property var matches: {
        const words = query.text.toLowerCase().split(/\s+/).filter(w => w !== "")
        const hits = found.filter(f => words.every(w => (f.label + " " + f.place + " " + f.words).toLowerCase().includes(w)))
        const named = f => words.every(w => f.label.toLowerCase().includes(w))
        return hits.filter(named).concat(hits.filter(f => !named(f)))
    }
    function shows(key) { return !searching && page === key }
    function scan() {
        const all = [], page0 = page, tab0 = output.tab
        for (const p of pages) {
            page = p.key // a page that is not shown does not know what it would show
            for (const t of p.key === "output" ? output.tabs : [{ key: tab0, label: "" }]) {
                output.tab = t.key
                collect(content, { page: p.key, tab: t.key, place: t.label !== "" ? p.label + ", " + t.label : p.label, group: "", view: null }, all)
            }
        }
        page = page0
        output.tab = tab0
        for (const a of studio ? studio.hotkeyActions : [])
            all.push({ page: "hotkeys", tab: tab0, place: "Hotkeys, " + a.group, label: a.label, words: "keys shortcut", hotkey: a.id })
        return all
    }
    function collect(item, spot, all) { // a setting is a label with its control; the texts after it explain it
        for (const c of item.children) {
            if (!c.visible || c.itemAtIndex) continue // the lists tell their own
            const at = c.reveal ? Object.assign({}, spot, { view: c }) : c.lock !== undefined && c.title ? Object.assign({}, spot, { group: c.title }) : spot
            const label = c.checkState !== undefined ? c.text : c.label
            if (label) {
                let words = (c.also || "") + " " + (c.unit || "")
                for (const part of c.children) {
                    if (part.model && part.model.length > 0 && part.model[0].label) words += " " + part.model.map(m => m.label).join(" ")
                    else if (part.text && part.echoMode === undefined) words += " " + part.text
                }
                all.push(Object.assign({}, at, { place: at.group !== "" && !at.place.endsWith(at.group) ? at.place + ", " + at.group : at.place, label: label, words: words, item: c }))
            } else if (typeof c.text === "string") {
                const last = all[all.length - 1]
                if (last && last.page === at.page && last.tab === at.tab && last.group === at.group) last.words += " " + c.text
            } else {
                collect(c, at, all)
            }
        }
    }
    function go(match) {
        query.text = ""
        page = match.page
        output.tab = match.tab
        arrive.match = match
        arrive.start()
    }
    Timer { // once the page is laid out
        id: arrive
        property var match: null
        interval: 50
        onTriggered: {
            const item = match.item
            if (match.hotkey) return shortcuts.show(match.hotkey)
            if (item && item.visible && match.view) match.view.reveal(item)
            const control = !item || !item.visible || !item.enabled ? nav : item.activeFocusOnTab ? item : item.nextItemInFocusChain()
            control.forceActiveFocus(Qt.TabFocusReason)
        }
    }
    Shortcut { sequences: [StandardKey.Find]; onActivated: { query.forceActiveFocus(Qt.ShortcutFocusReason); query.selectAll() } }

    onClosing: nav.forceActiveFocus() // a field that is being edited keeps what was typed

    title: "Settings - GetUp"
    flags: Qt.Dialog
    color: Theme.canvas
    width: 860
    height: 640
    minimumWidth: 640
    minimumHeight: 400

    FocusScope {
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: root.close() // an open list, a field being edited and a capture of keys take it first
        RowLayout {
            anchors.fill: parent
            anchors.margins: Theme.space3
            spacing: Theme.space3
            Rectangle {
                Layout.preferredWidth: 168
                Layout.fillHeight: true
                radius: Theme.radiusLg
                color: Theme.surface
                border.width: Theme.highContrast ? 1 : 0
                border.color: Theme.borderSubtle
                TextField {
                    id: query
                    objectName: "settingsSearch"
                    x: Theme.space2
                    y: Theme.space2
                    width: parent.width - 2 * x
                    height: Theme.controlHeight
                    leftPadding: Theme.space2 + 16 + Theme.space2
                    rightPadding: clear.visible ? clear.width + Theme.space2 : Theme.space2
                    verticalAlignment: TextInput.AlignVCenter
                    placeholderText: "Search"
                    placeholderTextColor: Theme.textSecondary
                    color: Theme.textPrimary
                    selectedTextColor: Theme.accentOn
                    selectionColor: Theme.accent
                    font.pixelSize: Theme.fontControl
                    selectByMouse: true
                    background: Rectangle {
                        radius: Theme.radiusSm
                        color: Theme.canvas
                        border.width: query.activeFocus ? 2 : 1
                        border.color: query.activeFocus ? Theme.accent : Theme.borderControl
                    }
                    onTextChanged: {
                        if (text.trim() === "") root.found = []
                        else if (!root.searching) root.found = root.scan()
                        if (root.searching) Accessible.announce(root.matches.length === 0 ? "No settings found" : root.matches.length + " found")
                    }
                    onAccepted: if (results.currentItem) root.go(root.matches[results.currentIndex])
                    Keys.onDownPressed: if (results.visible) results.forceActiveFocus(Qt.TabFocusReason)
                    Keys.onEscapePressed: (e) => { if (text === "") e.accepted = false; else text = "" }
                    Accessible.role: Accessible.EditableText
                    Accessible.name: "Search settings"
                    GIcon { x: Theme.space2; anchors.verticalCenter: parent.verticalCenter; name: "search"; color: Theme.textSecondary }
                    GButton {
                        id: clear
                        objectName: "settingsSearchClear"
                        visible: query.text !== ""
                        anchors.right: parent.right
                        anchors.rightMargin: 4 // inside the outline of the field
                        anchors.verticalCenter: parent.verticalCenter
                        width: height
                        height: parent.height - 8
                        padding: 0
                        glyph: "close"
                        Accessible.name: "Clear the search"
                        onClicked: { query.text = ""; query.forceActiveFocus(Qt.TabFocusReason) }
                    }
                }
                ListView { // one Tab stop; Up and Down change the page
                    id: nav
                    objectName: "settingsPages"
                    anchors.fill: parent
                    anchors.margins: Theme.space2
                    anchors.topMargin: query.y + query.height + Theme.space2
                    clip: true
                    spacing: Theme.space1
                    boundsBehavior: Flickable.StopAtBounds
                    activeFocusOnTab: true
                    model: root.pages
                    currentIndex: root.pages.findIndex(p => p.key === root.page)
                    onCurrentIndexChanged: {
                        if (currentIndex >= 0) root.page = root.pages[currentIndex].key
                        if (activeFocus && root.searching) query.text = "" // a page was chosen
                    }
                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool current: root.page === modelData.key && !root.searching
                        width: nav.width
                        height: Theme.controlHeight + Theme.space1
                        radius: Theme.radiusMd
                        color: current ? Theme.surfaceSelected : mouse.containsMouse ? Theme.surfaceRaised : "transparent"
                        border.width: activeFocus ? 2 : 0
                        border.color: Theme.accent
                        GIcon { id: glyph; x: Theme.space3; anchors.verticalCenter: parent.verticalCenter; name: modelData.key; color: parent.current ? Theme.accent : Theme.textSecondary }
                        Text {
                            anchors.left: glyph.right
                            anchors.leftMargin: Theme.space2
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.label
                            color: Theme.textPrimary
                            font.pixelSize: Theme.fontBody
                            font.weight: parent.current ? Font.DemiBold : Font.Normal
                        }
                        MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: { query.text = ""; root.page = modelData.key; nav.forceActiveFocus(Qt.MouseFocusReason) } }
                        Accessible.role: Accessible.PageTab
                        Accessible.name: modelData.label
                        Accessible.selected: current
                        Accessible.onPressAction: { query.text = ""; root.page = modelData.key }
                    }
                }
            }
            ColumnLayout {
                spacing: Theme.space3
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: Theme.radiusLg
                    color: Theme.surface
                    border.width: Theme.highContrast ? 1 : 0
                    border.color: Theme.borderSubtle
                    ColumnLayout {
                        id: content
                        anchors.fill: parent
                        anchors.margins: Theme.space4
                        spacing: Theme.space4
                        Text {
                            objectName: "settingsTitle"
                            text: root.searching ? "Search results" : root.pages.find(p => p.key === root.page).label
                            color: Theme.textPrimary
                            font.pixelSize: Theme.fontSectionTitle
                            font.weight: Font.DemiBold
                            Accessible.role: Accessible.Heading
                            Accessible.name: text
                        }
                        Text {
                            objectName: "settingsNothing"
                            visible: root.searching && root.matches.length === 0
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            wrapMode: Text.WordWrap
                            text: "No setting matches \"" + query.text.trim() + "\". What belongs to one scene, source or audio input is in the main window."
                            color: Theme.textSecondary
                            font.pixelSize: Theme.fontBody
                            Accessible.role: Accessible.StaticText
                            Accessible.name: text
                        }
                        ListView { // one Tab stop; Enter opens the setting
                            id: results
                            objectName: "settingsResults"
                            visible: root.searching && root.matches.length > 0
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            activeFocusOnTab: true
                            model: root.matches
                            onModelChanged: currentIndex = 0
                            ScrollBar.vertical: ScrollBar {}
                            Keys.onUpPressed: (e) => { if (currentIndex > 0) e.accepted = false; else query.forceActiveFocus(Qt.TabFocusReason) }
                            Keys.onReturnPressed: root.go(root.matches[currentIndex])
                            Keys.onEnterPressed: root.go(root.matches[currentIndex])
                            delegate: Rectangle {
                                id: hit
                                required property var modelData
                                required property int index
                                width: results.width - Theme.space3 // room for the scroll bar
                                height: texts.implicitHeight + 2 * Theme.space2
                                radius: Theme.radiusMd
                                color: ListView.isCurrentItem ? Theme.surfaceSelected : over.containsMouse ? Theme.surfaceRaised : "transparent" // Enter opens this one
                                border.width: activeFocus ? 2 : 0
                                border.color: Theme.accent
                                Column {
                                    id: texts
                                    x: Theme.space3
                                    width: parent.width - 2 * x
                                    anchors.verticalCenter: parent.verticalCenter
                                    Text { width: parent.width; elide: Text.ElideRight; text: hit.modelData.label; color: Theme.textPrimary; font.pixelSize: Theme.fontBody }
                                    Text { width: parent.width; elide: Text.ElideRight; text: hit.modelData.place; color: Theme.textSecondary; font.pixelSize: Theme.fontCaption }
                                }
                                MouseArea { id: over; anchors.fill: parent; hoverEnabled: true; onClicked: root.go(hit.modelData) }
                                Accessible.role: Accessible.ListItem
                                Accessible.name: modelData.label + ", in " + modelData.place
                                Accessible.selected: ListView.isCurrentItem
                                Accessible.onPressAction: root.go(modelData)
                            }
                        }
                        AppearancePanel { visible: root.shows("appearance"); studio: root.studio; onResetLayout: root.resetLayout(); onRunSetup: root.runSetup() }
                        StreamPanel { id: stream; visible: root.shows("stream"); studio: root.studio; onEncoderAsked: { root.outputTab = "streaming"; root.page = "output" } }
                        OutputPanel { id: output; visible: root.shows("output"); studio: root.studio }
                        DevicesPanel { visible: root.shows("audio"); studio: root.studio }
                        VideoPanel { visible: root.shows("video"); studio: root.studio }
                        ShortcutsPanel { id: shortcuts; visible: root.shows("hotkeys"); Layout.fillWidth: true; Layout.fillHeight: true; studio: root.studio }
                        AccessibilityPanel { visible: root.shows("accessibility"); studio: root.studio }
                        AdvancedPanel { visible: root.shows("advanced"); studio: root.studio }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space3
                    Text { // why a change was refused; otherwise whether the changes are on disk
                        objectName: "settingsStatus"
                        readonly property string refused: root.studio ? root.studio.message : ""
                        Layout.fillWidth: true
                        Layout.leftMargin: Theme.space1
                        wrapMode: Text.WordWrap
                        color: refused !== "" ? Theme.warning : Theme.textSecondary
                        font.pixelSize: Theme.fontCaption
                        text: refused !== "" ? refused : "Changes apply as you make them. " + root.saveText
                        Accessible.role: Accessible.StaticText
                        Accessible.name: text
                    }
                    GButton { objectName: "settingsClose"; text: "Close"; onClicked: root.close() }
                }
            }
        }
    }
}
