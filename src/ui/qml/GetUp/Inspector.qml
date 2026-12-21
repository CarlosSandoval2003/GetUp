import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import GetUp

// Inspector (DESIGN 4): properties of the selected source in the on-air scene. Geometry is in canvas
// pixels; source settings are generated from the live property list. Every edit goes through the
// controller, which validates in the engine; a rejected edit shows its reason in the status line and
// the field returns to the real value.
Flickable {
    id: root
    property var studio: null
    readonly property var sel: studio ? studio.selection : ({})
    readonly property string itemId: sel.id !== undefined ? sel.id : ""
    readonly property bool locked: sel.locked === true
    property var props: []

    function reload() { props = itemId !== "" && studio ? studio.properties(itemId) : [] }
    function geo(key, v) { const g = {}; g[key] = v; studio.setGeometry(itemId, g) }
    function setProp(name, v) { studio.setSourceProperty(itemId, name, String(v)); reload() }
    onItemIdChanged: reload()
    onVisibleChanged: if (visible) reload()

    clip: true
    contentWidth: width
    contentHeight: col.implicitHeight
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    Text {
        visible: root.itemId === ""
        width: parent.width
        wrapMode: Text.WordWrap
        color: Theme.textSecondary
        font.pixelSize: Theme.fontBody
        text: "Select a source in the list to edit its name, position, size, crop and settings."
    }

    ColumnLayout {
        id: col
        visible: root.itemId !== ""
        width: root.width - Theme.space3
        spacing: Theme.space2

        GField {
            Layout.fillWidth: true
            label: "Name"
            value: root.sel.name !== undefined ? root.sel.name : ""
            onCommitted: (v) => root.studio.renameSource(root.itemId, v)
        }

        Text {
            text: "Position and size"
            color: Theme.textPrimary
            font.pixelSize: Theme.fontBody
            font.weight: Font.DemiBold
            Layout.topMargin: Theme.space1
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Text {
            visible: root.locked
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.warning
            font.pixelSize: Theme.fontCaption
            text: "Locked: unlock the source to change position, size or crop."
        }
        Text {
            visible: !root.locked && root.sel.sizeKnown === false
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textSecondary
            font.pixelSize: Theme.fontCaption
            text: "Size is unavailable until the source shows a picture. Select it again once it does."
        }
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: Theme.space2
            rowSpacing: Theme.space2
            enabled: !root.locked
            GField { Layout.fillWidth: true; numeric: true; decimals: 1; label: "X"; unit: "px"; value: root.sel.x; onCommitted: (v) => root.geo("x", v) }
            GField { Layout.fillWidth: true; numeric: true; decimals: 1; label: "Y"; unit: "px"; value: root.sel.y; onCommitted: (v) => root.geo("y", v) }
            GField { Layout.fillWidth: true; numeric: true; decimals: 1; from: 1; enabled: root.sel.sizeKnown === true; label: "Width"; unit: "px"; value: root.sel.width; onCommitted: (v) => root.geo("width", v) }
            GField { Layout.fillWidth: true; numeric: true; decimals: 1; from: 1; enabled: root.sel.sizeKnown === true; label: "Height"; unit: "px"; value: root.sel.height; onCommitted: (v) => root.geo("height", v) }
            GField { Layout.fillWidth: true; numeric: true; decimals: 1; from: -360; to: 360; label: "Rotation"; unit: "deg"; value: root.sel.rotation; onCommitted: (v) => root.geo("rotation", v) }
        }

        Text {
            text: "Crop"
            color: Theme.textPrimary
            font.pixelSize: Theme.fontBody
            font.weight: Font.DemiBold
            Layout.topMargin: Theme.space1
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: Theme.space2
            rowSpacing: Theme.space2
            enabled: !root.locked
            GField { Layout.fillWidth: true; numeric: true; from: 0; label: "Left"; unit: "px"; value: root.sel.cropLeft; onCommitted: (v) => root.geo("cropLeft", v) }
            GField { Layout.fillWidth: true; numeric: true; from: 0; label: "Right"; unit: "px"; value: root.sel.cropRight; onCommitted: (v) => root.geo("cropRight", v) }
            GField { Layout.fillWidth: true; numeric: true; from: 0; label: "Top"; unit: "px"; value: root.sel.cropTop; onCommitted: (v) => root.geo("cropTop", v) }
            GField { Layout.fillWidth: true; numeric: true; from: 0; label: "Bottom"; unit: "px"; value: root.sel.cropBottom; onCommitted: (v) => root.geo("cropBottom", v) }
        }
        GButton {
            Layout.fillWidth: true
            text: "Reset size, rotation and crop"
            enabled: !root.locked
            onClicked: {
                const g = { rotation: 0, cropLeft: 0, cropTop: 0, cropRight: 0, cropBottom: 0 }
                if (root.sel.sizeKnown) { g.width = root.sel.sourceWidth; g.height = root.sel.sourceHeight }
                root.studio.setGeometry(root.itemId, g)
            }
        }

        Text {
            text: "Source settings"
            color: Theme.textPrimary
            font.pixelSize: Theme.fontBody
            font.weight: Font.DemiBold
            Layout.topMargin: Theme.space2
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Text {
            visible: root.props.length === 0
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textSecondary
            font.pixelSize: Theme.fontCaption
            text: "This source has no settings."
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
                    onToggled: root.setProp(row.modelData.name, checked)
                    indicator: Rectangle {
                        x: 0
                        y: (check.height - height) / 2
                        implicitWidth: 18
                        implicitHeight: 18
                        radius: 4
                        color: check.checked ? Theme.accent : Theme.canvas
                        border.width: check.visualFocus ? 2 : 1
                        border.color: check.visualFocus ? Theme.accent : Theme.borderSubtle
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
                    onCommitted: (v) => root.setProp(row.modelData.name, v)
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
                    onPicked: (v) => root.setProp(row.modelData.name, v)
                }
                Text {
                    visible: row.t !== "bool" && row.t !== "int" && row.t !== "float" && row.t !== "text" && row.t !== "path" && row.t !== "list"
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    color: Theme.textTertiary
                    font.pixelSize: Theme.fontCaption
                    text: row.modelData.label + ": this kind of setting cannot be edited in GetUp yet."
                }
            }
        }
    }
}
