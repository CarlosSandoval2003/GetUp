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
    onItemIdChanged: { captureLine.status = ""; reload() }
    onVisibleChanged: if (visible) reload()

    clip: true
    contentWidth: width
    contentHeight: col.implicitHeight
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar { Accessible.ignored: true }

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

        Text { // live state of a capture source: a closed window or a game on another GPU shows no picture
            id: captureLine
            property string status: ""
            visible: status !== ""
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            font.pixelSize: Theme.fontCaption
            color: status === "waiting" ? Theme.warning : Theme.textSecondary
            readonly property bool game: root.sel.typeId === "game_capture"
            text: status === "producing" ? "Capturing: picture received."
                : status === "inactive" ? "Not on air, so nothing is captured. Switch to this scene to start it."
                : "No picture yet. Check that the target is open and visible (not minimized)." + (game ? " If it is a game, it must run on the same GPU as GetUp: see Graphics adapter in Settings > Advanced." : "")
            Accessible.role: Accessible.StaticText
            Accessible.name: "Capture status: " + text
            Timer {
                interval: 1000; repeat: true; triggeredOnStart: true
                running: root.visible && root.itemId !== "" && root.studio !== null
                onTriggered: captureLine.status = root.studio.captureStatus(root.itemId)
            }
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
            text: "Arrange"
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
            enabled: !root.locked && root.sel.sizeKnown === true
            Repeater {
                model: [
                    { how: "flipH", label: "Flip horizontal" }, { how: "flipV", label: "Flip vertical" },
                    { how: "fit", label: "Fit to screen" }, { how: "stretch", label: "Stretch to screen" },
                    { how: "center", label: "Center" }, { how: "centerH", label: "Center horizontally" },
                    { how: "centerV", label: "Center vertically" }
                ]
                delegate: GButton {
                    required property var modelData
                    Layout.fillWidth: true
                    text: modelData.label
                    onClicked: root.studio.arrange(root.itemId, modelData.how)
                }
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
        PropertyEditor {
            Layout.fillWidth: true
            props: root.props
            onEdited: (name, value) => root.setProp(name, value)
        }

        FilterList {
            id: filtersSection
            objectName: "filtersSection"
            Layout.fillWidth: true
            studio: root.studio
            ownerId: root.itemId
        }
    }
}
