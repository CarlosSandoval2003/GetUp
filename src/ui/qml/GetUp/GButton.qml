import QtQuick
import QtQuick.Controls.Basic

// Opaque control button on semantic tokens. Focus ring is always visible for keyboard use.
Button {
    id: root
    property bool primary: false
    property bool compact: false // tighter side padding for buttons packed into a row
    implicitHeight: Theme.controlHeight
    implicitWidth: Math.max(Theme.controlHeight, label.implicitWidth + (compact ? Theme.space2 : Theme.space4) * 2)
    hoverEnabled: true
    font.pixelSize: Theme.fontControl
    font.weight: Font.Medium

    contentItem: Text {
        id: label
        text: root.text
        font: root.font
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        color: !root.enabled ? Theme.textTertiary : root.primary ? Theme.accentOn : Theme.textPrimary
    }
    background: Rectangle {
        radius: Theme.radiusSm
        color: root.primary ? Theme.accent : root.down ? Theme.surfaceSelected : root.hovered ? Theme.surfaceRaised : Theme.surface
        opacity: root.enabled ? 1.0 : 0.6
        border.width: root.visualFocus ? 2 : 1
        border.color: root.visualFocus ? Theme.accent : Theme.borderControl
    }
    Accessible.name: text
}
