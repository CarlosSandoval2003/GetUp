import QtQuick

// A panel of a window: the surface that groups its controls.
Rectangle {
    radius: Theme.radiusLg
    color: Theme.glassy ? "transparent" : Theme.surface
    border.width: Theme.highContrast ? 1 : 0
    border.color: Theme.borderSubtle
    GSheet { anchors.fill: parent; anchors.margins: parent.border.width; radius: parent.radius }
}
