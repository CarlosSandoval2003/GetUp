import QtQuick
import QtQuick.Controls.Basic

// Checkbox on semantic tokens: independent on/off option.
CheckBox {
    id: check
    font.pixelSize: Theme.fontControl
    hoverEnabled: true
    Accessible.name: text
    indicator: Rectangle {
        x: 0
        y: (check.height - height) / 2
        implicitWidth: 18
        implicitHeight: 18
        radius: 4
        color: check.checked ? Theme.accent : check.hovered ? Theme.surfaceRaised : Theme.canvas
        opacity: check.enabled ? 1 : 0.6
        border.width: check.visualFocus ? 2 : 1
        border.color: check.visualFocus ? Theme.accent : Theme.borderControl
        GIcon { anchors.centerIn: parent; visible: check.checked; name: "check"; color: Theme.accentOn }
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
