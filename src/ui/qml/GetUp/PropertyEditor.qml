import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import QtQuick.Dialogs
import GetUp

// Generated editor for a libobs property list (Studio.properties / filterProperties). It only emits edited(name, value);
// the owner sends it to the engine, which validates, and re-supplies the real values in `props`.
ColumnLayout {
    id: root
    property var props: []
    property string emptyText: "This source has no settings."
    signal edited(string name, var value)
    spacing: Theme.space2

    Text {
        visible: root.props.length === 0
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.textSecondary
        font.pixelSize: Theme.fontCaption
        text: root.emptyText
    }
    Repeater {
        model: root.props.filter(p => p.visible && p.type !== "button" && p.type !== "group")
        delegate: ColumnLayout {
            id: row
            required property var modelData
            Layout.fillWidth: true
            spacing: Theme.space1
            readonly property string t: modelData.type

            CheckBox {
                id: check
                visible: row.t === "bool"
                Layout.fillWidth: true
                enabled: row.modelData.enabled
                checked: row.modelData.value === "true"
                text: row.modelData.label
                font.pixelSize: Theme.fontControl
                onToggled: root.edited(row.modelData.name, checked)
                indicator: Rectangle {
                    x: 0
                    y: (check.height - height) / 2
                    implicitWidth: 18
                    implicitHeight: 18
                    radius: 4
                    color: check.checked ? Theme.accent : Theme.canvas
                    border.width: check.visualFocus ? 2 : 1
                    border.color: check.visualFocus ? Theme.accent : Theme.borderControl
                    Text { anchors.centerIn: parent; visible: check.checked; text: "\u2713"; color: Theme.accentOn; font.pixelSize: Theme.fontCaption; font.weight: Font.Bold }
                }
                contentItem: Text {
                    leftPadding: check.indicator.width + Theme.space2
                    text: check.text
                    font: check.font
                    wrapMode: Text.WordWrap
                    verticalAlignment: Text.AlignVCenter
                    color: check.enabled ? Theme.textPrimary : Theme.textTertiary
                }
            }
            GField {
                visible: row.t === "int" || row.t === "float" || row.t === "text" || row.t === "path"
                Layout.fillWidth: true
                enabled: row.modelData.enabled
                numeric: row.t === "int" || row.t === "float"
                decimals: row.t === "int" ? 0 : 3
                from: row.t === "int" || row.t === "float" ? row.modelData.min : -1e9
                to: row.t === "int" || row.t === "float" ? row.modelData.max : 1e9
                stepSize: row.modelData.step > 0 ? row.modelData.step : 1
                label: row.modelData.label
                value: row.t === "int" || row.t === "float" ? Number(row.modelData.value) : row.modelData.value
                onCommitted: (v) => root.edited(row.modelData.name, v)
            }
            Text {
                visible: row.t === "list"
                text: row.modelData.label
                color: Theme.textSecondary
                font.pixelSize: Theme.fontCaption
                elide: Text.ElideRight
                Layout.fillWidth: true
            }
            GCombo {
                visible: row.t === "list"
                Layout.fillWidth: true
                enabled: row.modelData.enabled
                current: row.modelData.value
                model: row.modelData.choices.filter(c => !c.placeholder || c.value === row.modelData.value)
                Accessible.name: row.modelData.label
                onPicked: (v) => root.edited(row.modelData.name, v)
            }
            Text {
                visible: row.t === "info"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.textSecondary
                font.pixelSize: Theme.fontCaption
                text: row.modelData.value !== "" ? row.modelData.value : row.modelData.label
            }
            // ---- colour: 0xAABBGGRR number <-> #RRGGBB (+ opacity when the property has alpha) ----
            ColumnLayout {
                id: colorRow
                visible: row.t === "color"
                Layout.fillWidth: true
                spacing: Theme.space1
                readonly property double v: row.t === "color" ? Number(row.modelData.value) : 0
                readonly property int cr: v % 256
                readonly property int cg: Math.floor(v / 256) % 256
                readonly property int cb: Math.floor(v / 65536) % 256
                readonly property int ca: Math.floor(v / 16777216) % 256
                function hex2(n) { return (n < 16 ? "0" : "") + n.toString(16) }
                readonly property string hex: "#" + hex2(cr) + hex2(cg) + hex2(cb)
                function send(r, g, b, a) { root.edited(row.modelData.name, String(a * 16777216 + b * 65536 + g * 256 + r)) }
                Text { text: row.modelData.label; color: Theme.textSecondary; font.pixelSize: Theme.fontCaption; elide: Text.ElideRight; Layout.fillWidth: true }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space2
                    Rectangle {
                        Layout.preferredWidth: Theme.controlHeight
                        Layout.preferredHeight: Theme.controlHeight
                        radius: Theme.radiusMd
                        color: Qt.rgba(colorRow.cr / 255, colorRow.cg / 255, colorRow.cb / 255, 1)
                        border.width: swatchArea.activeFocus ? 2 : 1
                        border.color: swatchArea.activeFocus ? Theme.accent : Theme.borderControl
                        MouseArea { id: swatchArea; anchors.fill: parent; enabled: row.modelData.enabled; activeFocusOnTab: true; onClicked: picker.open()
                            Keys.onReturnPressed: picker.open(); Keys.onSpacePressed: picker.open()
                            // the focus stop is this item, so it carries the role and name (the parent rectangle is only the swatch)
                            Accessible.role: Accessible.Button
                            Accessible.name: row.modelData.label + ", " + colorRow.hex + ". Opens the colour picker"
                            Accessible.onPressAction: picker.open() }
                    }
                    GField {
                        Layout.fillWidth: true
                        enabled: row.modelData.enabled
                        label: "Hex"
                        value: colorRow.hex
                        onCommitted: (txt) => {
                            const m = /^#?([0-9a-fA-F]{2})([0-9a-fA-F]{2})([0-9a-fA-F]{2})$/.exec(String(txt).trim())
                            if (m) colorRow.send(parseInt(m[1], 16), parseInt(m[2], 16), parseInt(m[3], 16), row.modelData.alpha ? colorRow.ca : 255)
                            else colorRow.send(colorRow.cr, colorRow.cg, colorRow.cb, colorRow.ca) // refused: show the real value again
                        }
                    }
                    GField {
                        visible: row.modelData.alpha
                        Layout.preferredWidth: 110
                        enabled: row.modelData.enabled
                        numeric: true
                        from: 0; to: 100
                        label: "Opacity"
                        unit: "%"
                        value: Math.round(colorRow.ca * 100 / 255)
                        onCommitted: (pct) => colorRow.send(colorRow.cr, colorRow.cg, colorRow.cb, Math.round(Number(pct) * 255 / 100))
                    }
                }
                ColorDialog {
                    id: picker
                    title: row.modelData.label
                    selectedColor: Qt.rgba(colorRow.cr / 255, colorRow.cg / 255, colorRow.cb / 255, 1)
                    onAccepted: colorRow.send(Math.round(selectedColor.r * 255), Math.round(selectedColor.g * 255), Math.round(selectedColor.b * 255), row.modelData.alpha ? colorRow.ca : 255)
                }
            }
            // ---- font: face, size, bold / italic (the module renders; the object is {face, size, style, flags}) ----
            ColumnLayout {
                id: fontRow
                visible: row.t === "font"
                Layout.fillWidth: true
                spacing: Theme.space1
                readonly property var f: { try { return row.t === "font" && row.modelData.value !== "" ? JSON.parse(row.modelData.value) : ({}) } catch (e) { return ({}) } }
                readonly property string face: f.face !== undefined ? f.face : ""
                readonly property int size: f.size !== undefined ? f.size : 32
                readonly property int flags: f.flags !== undefined ? f.flags : 0
                function send(face, size, flags) {
                    const style = (flags & 1 ? "Bold" : "") + (flags & 1 && flags & 2 ? " " : "") + (flags & 2 ? "Italic" : (flags & 1 ? "" : "Regular"))
                    root.edited(row.modelData.name, JSON.stringify({ face: face, size: size, style: style, flags: flags }))
                }
                readonly property var families: {
                    const l = Qt.fontFamilies()
                    return (face !== "" && l.indexOf(face) < 0 ? [face] : []).concat(l).map(n => ({ label: n, value: n, disabled: false }))
                }
                Text { text: row.modelData.label; color: Theme.textSecondary; font.pixelSize: Theme.fontCaption; elide: Text.ElideRight; Layout.fillWidth: true }
                GCombo {
                    Layout.fillWidth: true
                    enabled: row.modelData.enabled
                    current: fontRow.face
                    model: fontRow.families
                    Accessible.name: row.modelData.label + " family"
                    onPicked: (v) => fontRow.send(v, fontRow.size, fontRow.flags)
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.space2
                    GField {
                        Layout.fillWidth: true
                        enabled: row.modelData.enabled
                        numeric: true
                        from: 1; to: 2000
                        label: "Size"
                        unit: "px"
                        value: fontRow.size
                        onCommitted: (v) => fontRow.send(fontRow.face, Number(v), fontRow.flags)
                    }
                    GButton { text: "Bold"; primary: (fontRow.flags & 1) !== 0; Accessible.name: "Bold, " + ((fontRow.flags & 1) ? "on" : "off"); onClicked: fontRow.send(fontRow.face, fontRow.size, fontRow.flags ^ 1) }
                    GButton { text: "Italic"; primary: (fontRow.flags & 2) !== 0; Accessible.name: "Italic, " + ((fontRow.flags & 2) ? "on" : "off"); onClicked: fontRow.send(fontRow.face, fontRow.size, fontRow.flags ^ 2) }
                }
            }
            Text {
                visible: row.t !== "bool" && row.t !== "color" && row.t !== "font" && row.t !== "int" && row.t !== "float" && row.t !== "text" && row.t !== "path" && row.t !== "list" && row.t !== "info"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.textTertiary
                font.pixelSize: Theme.fontCaption
                text: row.modelData.label + ": this kind of setting cannot be edited in GetUp yet."
            }
        }
    }
}
