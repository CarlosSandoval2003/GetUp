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
                ListView { // one Tab stop; Up and Down change the page
                    id: nav
                    objectName: "settingsPages"
                    anchors.fill: parent
                    anchors.margins: Theme.space2
                    clip: true
                    spacing: Theme.space1
                    boundsBehavior: Flickable.StopAtBounds
                    activeFocusOnTab: true
                    model: root.pages
                    currentIndex: root.pages.findIndex(p => p.key === root.page)
                    onCurrentIndexChanged: if (currentIndex >= 0) root.page = root.pages[currentIndex].key
                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool current: root.page === modelData.key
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
                        MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: { root.page = modelData.key; nav.forceActiveFocus(Qt.MouseFocusReason) } }
                        Accessible.role: Accessible.PageTab
                        Accessible.name: modelData.label
                        Accessible.selected: current
                        Accessible.onPressAction: root.page = modelData.key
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
                        anchors.fill: parent
                        anchors.margins: Theme.space4
                        spacing: Theme.space4
                        Text {
                            text: root.pages.find(p => p.key === root.page).label
                            color: Theme.textPrimary
                            font.pixelSize: Theme.fontSectionTitle
                            font.weight: Font.DemiBold
                            Accessible.role: Accessible.Heading
                            Accessible.name: text
                        }
                        AppearancePanel { visible: root.page === "appearance"; studio: root.studio; onResetLayout: root.resetLayout(); onRunSetup: root.runSetup() }
                        StreamPanel { id: stream; visible: root.page === "stream"; studio: root.studio; onEncoderAsked: { root.outputTab = "streaming"; root.page = "output" } }
                        OutputPanel { id: output; visible: root.page === "output"; studio: root.studio }
                        DevicesPanel { visible: root.page === "audio"; studio: root.studio }
                        VideoPanel { visible: root.page === "video"; studio: root.studio }
                        ShortcutsPanel { visible: root.page === "hotkeys"; Layout.fillWidth: true; Layout.fillHeight: true; studio: root.studio }
                        AccessibilityPanel { visible: root.page === "accessibility"; studio: root.studio }
                        AdvancedPanel { visible: root.page === "advanced"; studio: root.studio }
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
