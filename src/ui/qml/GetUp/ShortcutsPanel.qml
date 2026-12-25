import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import GetUp

// Global hotkeys: the keys of each command, set by pressing them. A refusal or a note stays under its own command.
ColumnLayout {
    id: root
    property var studio: null
    readonly property var actions: studio ? studio.hotkeyActions : []
    readonly property var hk: studio ? studio.hotkeys : ({ enabled: false, capturing: "", problemId: "", problem: "", rows: {} })
    spacing: Theme.space2
    function show(id) {
        const i = actions.findIndex(a => a.id === id)
        list.positionViewAtIndex(i, ListView.Contain)
        const row = list.itemAtIndex(i)
        if (row) row.nextItemInFocusChain().forceActiveFocus(Qt.TabFocusReason)
    }

    GCheck {
        Layout.fillWidth: true
        text: "Use global hotkeys"
        enabled: root.actions.length > 0
        checked: root.hk.enabled
        onToggled: root.studio.setHotkeysEnabled(checked)
    }
    Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.textTertiary
        font.pixelSize: Theme.fontCaption
        text: "They work in every program while GetUp is open, and those programs stop receiving the keys."
    }
    ListView {
        id: list
        objectName: "hotkeyList"
        readonly property real labelWidth: Math.min(260, width * 0.45) // scene names can be long
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: Theme.space2
        boundsBehavior: Flickable.StopAtBounds
        cacheBuffer: 10000 // Tab only reaches rows that exist
        ScrollBar.vertical: ScrollBar {}
        model: root.actions.length
        delegate: ColumnLayout {
            id: row
            required property int index
            readonly property var action: root.actions[index] || ({ id: "", label: "", group: "" })
            readonly property var bound: root.hk.rows[action.id] || null
            readonly property bool capturing: action.id !== "" && root.hk.capturing === action.id
            readonly property string problem: root.hk.problemId === action.id ? root.hk.problem : bound !== null ? bound.note : ""
            readonly property string spoken: action.group === "Recording" ? action.label : action.group + " " + action.label
            function reveal() { if (keysButton.activeFocus) list.positionViewAtIndex(index, ListView.Contain) }
            onHeightChanged: reveal() // a hint or a refusal appeared under the keys
            width: list.width - Theme.space3 // room for the scroll bar
            spacing: Theme.space1

            Text {
                visible: row.index === 0 || root.actions[row.index - 1].group !== row.action.group
                Layout.topMargin: row.index === 0 ? 0 : Theme.space2
                text: row.action.group
                color: Theme.textPrimary
                font.pixelSize: Theme.fontBody
                font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space1
                Text {
                    Layout.preferredWidth: list.labelWidth
                    Layout.rightMargin: Theme.space2
                    horizontalAlignment: Text.AlignRight
                    text: row.action.label
                    elide: Text.ElideRight
                    color: Theme.textSecondary
                    font.pixelSize: Theme.fontControl
                    Accessible.ignored: true // part of the button's name
                }
                GButton {
                    id: keysButton
                    objectName: "hotkeyKeys"
                    Layout.fillWidth: true
                    compact: true
                    selected: row.capturing
                    text: row.capturing ? "Press the keys\u2026" : row.bound !== null ? row.bound.keys : "Set keys"
                    Accessible.name: row.capturing ? "Press the new keys for " + row.spoken : row.spoken + ": " + (row.bound !== null ? row.bound.keys : "no keys")
                    Accessible.description: row.capturing ? hint.text : row.problem !== "" ? row.problem : "Sets the keys"
                    onClicked: root.studio.captureHotkey(row.action.id)
                    onActiveFocusChanged: row.reveal()
                }
                GButton {
                    objectName: "hotkeyClear"
                    visible: row.bound !== null
                    glyph: "close"
                    Accessible.name: "Remove the keys of " + row.spoken
                    onClicked: { keysButton.forceActiveFocus(Qt.TabFocusReason); root.studio.clearHotkey(row.action.id) } // this button is about to go
                }
            }
            Text {
                id: hint
                visible: text !== ""
                Layout.fillWidth: true
                Layout.leftMargin: list.labelWidth + Theme.space3
                wrapMode: Text.WordWrap
                color: row.capturing ? Theme.textSecondary : Theme.warning
                font.pixelSize: Theme.fontCaption
                text: row.capturing ? "Esc cancels. If nothing happens, another program already uses those keys." : row.problem
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
        }
    }
}
