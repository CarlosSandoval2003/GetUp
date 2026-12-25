import QtQuick
import QtQuick.Layouts

// A choice between a few views (DESIGN 5, segmented control): a track, and a thumb that moves to the chosen one.
Item {
    id: root
    property var model: [] // [{ key, label }], and `name` when a screen reader needs more than the label
    property string current: ""
    signal picked(string key)
    function focusOn(key) { cells.itemAt(model.findIndex(m => m.key === key)).forceActiveFocus() }

    // Where the thumb is, counted in cells: it only moves slowly between two choices, not when the window changes its size.
    property real at: Math.max(0, model.findIndex(m => m.key === current))
    Behavior on at { NumberAnimation { duration: Theme.motionMove; easing.type: Easing.OutCubic } }

    implicitWidth: { // the layout adds up the cells, but they are all as wide as the widest
        let widest = 0
        for (let i = 0; i < cells.count; ++i) widest = Math.max(widest, cells.itemAt(i).implicitWidth)
        return widest * cells.count + 4
    }
    implicitHeight: Theme.controlHeight
    GFace {
        anchors.fill: parent
        radius: height / 2
        fillA: Theme.track
        sheen: 0
    }
    GFace {
        objectName: "thumb"
        x: row.x + root.at * width
        y: row.y
        width: row.width / root.model.length
        height: row.height
        radius: height / 2
        fillA: Theme.thumb
        rim: Theme.selectedRim
        even: Theme.dark && !Theme.highContrast ? 0 : 1
        bleed: Theme.lift
    }
    RowLayout {
        id: row
        anchors.fill: parent
        anchors.margins: 2
        spacing: 0
        uniformCellSizes: true
        Repeater {
            id: cells
            model: root.model
            delegate: GButton {
                required property var modelData
                readonly property bool current: root.current === modelData.key
                objectName: modelData.key
                Layout.fillWidth: true
                Layout.fillHeight: true
                flat: true
                compact: true
                pill: true
                text: modelData.label
                foreground: current || hovered ? Theme.textPrimary : Theme.textSecondary
                font.weight: current ? Font.DemiBold : Font.Medium
                Accessible.name: modelData.name || modelData.label
                Accessible.role: Accessible.PageTab
                Accessible.selected: current
                onClicked: root.picked(modelData.key)
            }
        }
    }
}
