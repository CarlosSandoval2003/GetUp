import QtQuick
import QtQuick.Controls.Basic

// An option that is on or off, as a switch. It is a CheckBox for the keyboard and for a screen reader.
CheckBox {
    id: check
    font.pixelSize: Theme.fontControl
    hoverEnabled: true
    Accessible.name: text
    indicator: GFace {
        y: (check.height - height) / 2
        implicitWidth: 40
        implicitHeight: 22
        radius: height / 2
        fillA: check.checked ? Theme.mainA : Theme.switchOff
        sheen: 0
        rim: check.visualFocus ? Theme.textPrimary : "transparent"
        line: 2
        even: 1
        opacity: check.enabled ? 1 : 0.5
        Behavior on fillA { ColorAnimation { duration: Theme.motionMove } }
        GFace { // the place of the thumb says it too, not only the colour
            readonly property real wide: check.down && !Theme.still ? 25 : 22
            x: check.checked ? parent.width - wide - 3 : 3
            y: 3
            width: wide
            height: 16
            radius: height / 2
            fillA: Theme.mainOn
            sheen: 0
            rim: "transparent"
            bleed: 2
            Behavior on x { NumberAnimation { duration: Theme.motionMove; easing.type: Easing.OutCubic } }
            Behavior on width { NumberAnimation { duration: Theme.motionPress } }
        }
    }
    contentItem: Text {
        leftPadding: check.indicator.width + (check.text === "" ? 0 : Theme.space2)
        text: check.text
        font: check.font
        wrapMode: Text.WordWrap
        verticalAlignment: Text.AlignVCenter
        color: check.enabled ? Theme.textPrimary : Theme.textTertiary
    }
}
