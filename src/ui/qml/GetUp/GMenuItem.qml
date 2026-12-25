import QtQuick
import QtQuick.Controls.Basic

MenuItem {
    id: root
    property string keys: "" // the shortcut that does the same
    property bool danger: false
    implicitHeight: Theme.controlHeight
    leftPadding: Theme.space2
    rightPadding: Theme.space2
    font.pixelSize: Theme.fontControl
    contentItem: Item {
        implicitWidth: label.implicitWidth + (root.keys === "" ? 0 : Theme.space6 + shortcut.implicitWidth)
        Text {
            id: label
            anchors.verticalCenter: parent.verticalCenter
            text: root.text
            font: root.font
            color: !root.enabled ? Theme.textTertiary : root.danger ? Theme.danger : Theme.textPrimary
        }
        Text {
            id: shortcut
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: root.keys
            color: Theme.textTertiary
            font.pixelSize: Theme.fontCaption
        }
    }
    background: Rectangle {
        radius: Theme.radiusLg - 4
        color: root.highlighted ? Theme.surfaceSelected : "transparent"
        border.width: root.highlighted ? 1 : 0
        border.color: Theme.accent
        opacity: root.enabled ? 1 : 0.6
    }
    Accessible.name: text
    Accessible.description: keys === "" ? "" : "Shortcut " + keys
}
