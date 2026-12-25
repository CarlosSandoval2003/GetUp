import QtQuick
import QtQuick.Controls.Basic

// Labeled input on semantic tokens (DESIGN 5: persistent label, visible focus, inline error).
// Commits on Enter or focus loss, so a typed value is one undo step instead of one per keystroke.
// Numeric mode parses the entry, clamps it to [from, to] and reverts to the model value when it is not a
// number; Up/Down step by `stepSize` (Shift = x10).
Item {
    id: root
    property string label: ""
    property string unit: ""
    property string spokenName: caption.text // for a screen reader, when two fields of a page share their label
    property real labelWidth: 0 // more than 0: the label stands at the left of the field, this wide
    property var value: ""
    property bool numeric: false
    property bool secret: false // masks the entry (stream keys); the field never shows the stored value
    property string error: "" // shown under the field; cleared by the next edit
    property int decimals: 0
    property real from: -1e9
    property real to: 1e9
    property real stepSize: 1
    signal committed(var value)
    signal finished() // the entry ended: committed, unchanged, or abandoned with Escape

    implicitHeight: field.y + Theme.controlHeight + (error !== "" ? problem.implicitHeight + Theme.space1 : 0)
    implicitWidth: 120
    opacity: enabled ? 1.0 : 0.6

    function format(v) {
        if (!numeric)
            return v === undefined || v === null ? "" : String(v)
        const n = Number(v)
        return isFinite(n) ? String(parseFloat(n.toFixed(decimals))) : ""
    }
    function focusEntry() { field.forceActiveFocus(); field.selectAll() }
    function commit() {
        finished()
        let out = field.text
        if (numeric) {
            const n = Number(field.text.trim().replace(",", "."))
            if (field.text.trim() === "" || !isFinite(n)) {
                error = "Enter a number. The previous value was kept."
                revert()
                return
            }
            out = Math.min(to, Math.max(from, decimals === 0 ? Math.round(n) : n))
        }
        error = ""
        if (String(out) !== String(root.value))
            committed(out)
        revert() // show the model's answer: the engine may have rejected or adjusted the edit
    }
    function revert() {
        field.text = format(root.value)
        field.text = Qt.binding(() => root.format(root.value))
    }
    function step(dir, shift) {
        const n = Number(root.value) + dir * stepSize * (shift ? 10 : 1)
        committed(Math.min(to, Math.max(from, decimals === 0 ? Math.round(n) : n)))
    }

    component Well: GFace { // what holds typed text: the only control with an outline
        property bool focused: false
        property bool wrong: false
        fillA: Theme.canvas
        sheen: 0
        rim: wrong ? Theme.danger : focused ? Theme.accent : Theme.borderControl
        line: focused ? 2 : 1
        even: 1
    }
    Text {
        id: caption
        text: root.label + (root.unit !== "" ? " (" + root.unit + ")" : "")
        color: Theme.textSecondary
        font.pixelSize: root.labelWidth > 0 ? Theme.fontControl : Theme.fontCaption
        elide: Text.ElideRight
        width: root.labelWidth > 0 ? root.labelWidth : parent.width
        height: root.labelWidth > 0 ? Theme.controlHeight : implicitHeight
        horizontalAlignment: root.labelWidth > 0 ? Text.AlignRight : Text.AlignLeft
        verticalAlignment: Text.AlignVCenter
        Accessible.ignored: !root.secret // the field says it
        Accessible.name: text
    }
    TextField {
        id: field
        x: root.labelWidth > 0 ? root.labelWidth + Theme.space3 : 0
        y: root.labelWidth > 0 ? 0 : caption.implicitHeight + Theme.space1
        width: parent.width - x
        height: Theme.controlHeight
        text: root.format(root.value)
        color: Theme.textPrimary
        selectedTextColor: Theme.accentOn
        selectionColor: Theme.accent
        font.pixelSize: Theme.fontControl
        selectByMouse: true
        leftPadding: Theme.space2
        rightPadding: Theme.space2
        verticalAlignment: TextInput.AlignVCenter
        echoMode: root.secret ? TextInput.Password : TextInput.Normal
        inputMethodHints: root.numeric ? Qt.ImhFormattedNumbersOnly : root.secret ? (Qt.ImhSensitiveData | Qt.ImhNoPredictiveText) : Qt.ImhNone
        background: Well { focused: field.activeFocus; wrong: root.error !== "" }
        onEditingFinished: root.commit()
        onTextEdited: root.error = ""
        // A long entry (a folder path) shows its start when idle, not wherever the caret was left.
        onTextChanged: if (!activeFocus) cursorPosition = 0
        onActiveFocusChanged: {
            if (!activeFocus) cursorPosition = 0
            else if (root.secret) Accessible.announce(root.spokenName) // see Component.onCompleted
        }
        Keys.onUpPressed: (e) => { if (root.numeric) root.step(1, e.modifiers & Qt.ShiftModifier); else e.accepted = false }
        Keys.onDownPressed: (e) => { if (root.numeric) root.step(-1, e.modifiers & Qt.ShiftModifier); else e.accepted = false }
        Keys.onEscapePressed: { root.revert(); field.focus = false; root.finished() }
        Accessible.role: Accessible.EditableText
        Accessible.name: root.spokenName
        Component.onCompleted: if (root.secret) Accessible.labelledBy = caption // Qt gives Windows no name for a password field, only who labels it; null would crash
        Accessible.description: root.error
    }
    GAlert {
        id: problem
        visible: root.error !== ""
        anchors.top: field.bottom
        anchors.topMargin: Theme.space1
        x: field.x
        width: field.width
        text: root.error
        color: Theme.danger
    }
}
