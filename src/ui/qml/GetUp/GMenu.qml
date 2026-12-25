import QtQuick
import QtQuick.Controls.Basic

// Menu of a row or of the picture. It is a window of its own, because the native preview paints over anything drawn inside the main one.
// Everything in it can also be done without it.
Menu {
    popupType: Popup.Window
    padding: Theme.space1
    background: Rectangle {
        implicitWidth: 230
        radius: Theme.radiusLg
        color: Theme.solid.surfaceRaised
        border.width: 1
        border.color: Theme.borderControl
        GSheet { anchors.fill: parent; radius: parent.radius; raised: true }
    }
}
