import QtQuick
import QtQuick.Effects

// GetUp "regular" glass for transient surfaces (popups, menus): blurred backdrop, tint, edge highlight. In the Glass style, a sheet like
// the panels.
// Falls back to an opaque surface for reduced transparency, high contrast, performance, software rendering, and in any window but
// the main one: a texture cannot cross windows.
// shortcut: no refraction and no elevation shadow; add them as a shader once their GPU cost is measured.
Item {
    id: root
    property real radius: Theme.radiusLg
    readonly property bool glass: !Theme.glassy && !Theme.opaqueMaterials && Theme.backdrop !== null && Theme.backdrop.Window.window === Window.window && GraphicsInfo.api !== GraphicsInfo.Software
    property rect region
    function place() {
        if (glass)
            region = Theme.backdrop.mapFromItem(root, 0, 0, width, height)
    }
    onWidthChanged: place()
    onHeightChanged: place()
    onVisibleChanged: if (visible) Qt.callLater(place) // the popup has its final position one turn later

    Loader {
        anchors.fill: parent
        active: root.glass && root.visible
        onLoaded: root.place()
        sourceComponent: Item {
            ShaderEffectSource {
                id: sample
                anchors.fill: parent
                sourceItem: Theme.backdrop
                sourceRect: root.region
                textureSize: Qt.size(Math.max(1, width / 2), Math.max(1, height / 2))
                visible: false
            }
            Rectangle { id: mask; anchors.fill: parent; radius: root.radius; visible: false; layer.enabled: true }
            MultiEffect {
                anchors.fill: parent
                source: sample
                autoPaddingEnabled: false
                blurEnabled: true
                blur: 1.0
                blurMax: Theme.glassBlur
                maskEnabled: true
                maskSource: mask
            }
        }
    }
    GSheet { anchors.fill: parent; radius: root.radius; raised: true }
    Rectangle { anchors.fill: parent; visible: !Theme.glassy; radius: root.radius; color: Theme.surfaceRaised; opacity: root.glass ? Theme.glassTint : 1 }
    Rectangle {
        anchors.fill: parent
        visible: !Theme.glassy
        radius: root.radius
        color: "transparent"
        border.width: 1
        border.color: root.glass ? Qt.rgba(1, 1, 1, Theme.glassHighlight) : Theme.borderControl
    }
}
