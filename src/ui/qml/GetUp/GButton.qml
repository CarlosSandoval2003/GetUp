import QtQuick
import QtQuick.Controls.Basic

// Control button on semantic tokens. Focus ring is always visible for keyboard use.
// primary = the one main action; selected = current tab or toggle that is on; danger = stops or removes
// something; busy = work in progress; glyph = a GIcon name (then give it an Accessible.name).
Button {
    id: root
    property bool primary: false
    property bool selected: false
    property bool danger: false
    property bool busy: false
    property bool compact: false // tighter side padding for buttons packed into a row
    property string glyph: ""
    readonly property color foreground: !enabled ? Theme.textTertiary : primary ? Theme.accentOn : danger ? Theme.danger : Theme.textPrimary
    implicitHeight: Theme.controlHeight
    implicitWidth: Math.max(Theme.controlHeight, contentItem.implicitWidth + (compact || glyph !== "" ? Theme.space2 : Theme.space4) * 2)
    hoverEnabled: true
    font.pixelSize: Theme.fontControl
    font.weight: selected ? Font.DemiBold : Font.Medium // weight and border mark selection, not colour alone

    contentItem: Item {
        // From the full label, not the row: the label elides to the button's width, so a squeezed or hidden button would never grow back.
        implicitWidth: (icon.visible ? icon.width : 0) + (label.visible ? label.implicitWidth : 0) + (icon.visible && label.visible ? row.spacing : 0)
        Row {
            id: row
            anchors.centerIn: parent
            spacing: Theme.space1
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
                width: Math.min(implicitWidth, root.availableWidth - (root.busy ? 20 : 0))
                anchors.verticalCenter: parent.verticalCenter
            }
        }
    }
    background: Rectangle {
        radius: Theme.radiusSm
        color: root.primary ? (root.down ? Qt.darker(Theme.accent, 1.15) : root.hovered ? Qt.lighter(Theme.accent, 1.08) : Theme.accent)
             : root.down || root.selected ? Theme.surfaceSelected : root.hovered ? Theme.surfaceRaised : Theme.surface
        opacity: root.enabled ? 1.0 : 0.6
        border.width: root.visualFocus ? 2 : 1
        border.color: root.visualFocus && root.primary ? Theme.textPrimary : root.visualFocus || root.selected ? Theme.accent : root.danger && root.enabled ? Theme.danger : Theme.borderControl
        Behavior on color { ColorAnimation { duration: root.down ? Theme.motionPress : Theme.motionHover } }
    }
    ToolTip.visible: glyph !== "" && text === "" && (hovered || visualFocus)
    ToolTip.delay: 500
    ToolTip.text: Accessible.name
    Accessible.name: text
}
