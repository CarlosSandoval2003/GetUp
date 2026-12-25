import QtQuick
import QtQuick.Controls.Basic

// Button on semantic tokens. Its fill says what it is, and the label what it does; the outline is for the focus and for high contrast.
// primary = the one main action; selected = a toggle that is on; danger = stops or removes something; busy = work in progress;
// flat = no body until the pointer is on it, for groups and rows; pill = a capsule, for the few actions outside the panels;
// glyph = a GIcon name (without a text it is a circle, and needs an Accessible.name).
Button {
    id: root
    property bool primary: false
    property bool selected: false
    property bool danger: false
    property bool busy: false
    property bool compact: false // tighter side padding for buttons packed into a row
    property bool pill: false
    property string glyph: ""
    readonly property bool lone: glyph !== "" && text === ""
    property color foreground: primary ? Theme.mainOn : !enabled ? Theme.textTertiary : danger ? (flat ? Theme.danger : Theme.dangerOn) : Theme.textPrimary
    implicitHeight: Theme.controlHeight
    implicitWidth: lone ? implicitHeight : Math.max(implicitHeight, contentItem.implicitWidth + (compact ? Theme.space2 : Theme.space4) * 2)
    horizontalPadding: Theme.space1 // the room at the sides is in implicitWidth; the style's own would cut the label of a narrow button
    hoverEnabled: true
    font.pixelSize: Theme.fontControl
    font.weight: selected || primary ? Font.DemiBold : Font.Medium // the weight and the rim mark a selection, not only the colour
    scale: down && !Theme.still ? 0.96 : 1
    Behavior on scale { NumberAnimation { duration: Theme.motionPress; easing.type: Easing.OutCubic } }

    contentItem: Item {
        // From the full label, not the row: the label elides to the button's width, so a squeezed or hidden button would never grow back.
        implicitWidth: (icon.visible ? icon.width : 0) + (label.visible ? label.implicitWidth : 0) + (icon.visible && label.visible ? row.spacing : 0)
        opacity: root.enabled ? 1 : 0.7
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 6
            GIcon {
                id: icon
                visible: root.busy || root.glyph !== ""
                name: root.busy ? "busy" : root.glyph
                color: root.foreground
                anchors.verticalCenter: parent.verticalCenter
            }
            Text {
                id: label
                visible: text !== ""
                text: root.text
                font: root.font
                color: root.foreground
                elide: Text.ElideRight
                width: Math.min(implicitWidth, root.availableWidth - (icon.visible ? icon.width + row.spacing : 0))
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
    background: GFace {
        readonly property color body: root.danger && !root.flat ? (root.down || root.hovered ? Theme.dangerHover : Theme.dangerFill)
            : root.selected ? Theme.surfaceSelected
            : root.down || root.hovered ? Theme.controlHover
            : root.flat ? Qt.alpha(Theme.controlHover, 0) : Theme.control
        radius: root.pill || root.lone || root.primary ? height / 2 : Theme.radiusLg
        fillA: root.primary ? Theme.mainA : body
        fillB: root.primary ? Theme.mainB : body
        rim: root.visualFocus ? (root.primary ? Theme.textPrimary : Theme.accent) : root.selected ? Theme.selectedRim
            : root.flat && !root.hovered && !root.down ? "transparent" : root.primary ? Theme.mainRim : Theme.rim
        line: root.visualFocus ? 2 : 1
        even: root.visualFocus || Theme.highContrast || (root.selected && !Theme.dark) ? 1 : 0
        sheen: root.down || (root.flat && !root.hovered && !root.selected) ? 0 : root.primary ? Theme.mainSheens[root.hovered ? 1 : 0] : Theme.sheen
        shadow: root.primary ? Theme.mainShadow : Theme.controlShadow
        bleed: root.flat || !root.enabled ? 0 : root.primary ? Theme.glow : Theme.lift
        opacity: root.enabled ? 1 : 0.55
        Behavior on fillA { ColorAnimation { duration: root.down ? Theme.motionPress : Theme.motionHover } }
        Behavior on fillB { ColorAnimation { duration: root.down ? Theme.motionPress : Theme.motionHover } }
    }
    ToolTip.visible: lone && (hovered || visualFocus)
    ToolTip.delay: 500
    ToolTip.text: Accessible.name
    Accessible.name: text
}
