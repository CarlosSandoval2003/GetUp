import QtQuick
import QtQuick.Effects

// The glass of the Glass style (DESIGN 2), behind the content of a panel, a menu or a window. Nothing at all in the other style.
// radius 0 fills a window; with cover 0 it is the light that the other sheets let through.
Loader {
    id: root
    property real radius: Theme.radiusLg
    property bool raised: false // menus: over the panels
    property real cover: raised ? Theme.menuCover : Theme.sheetCover
    active: Theme.glassy && visible
    sourceComponent: Item {
        RectangularShadow {
            anchors.fill: parent
            visible: root.radius > 0
            radius: root.radius
            offset.y: root.raised ? 8 : 3
            blur: root.raised ? 28 : 14
            color: Theme.glass.shadow
        }
        ShaderEffect {
            id: glass
            anchors.fill: parent
            layer.enabled: true // drawn again only when something here changes
            property real radius: root.radius
            property real cover: root.cover
            property real rim: Theme.dark ? 0.55 : 0.95
            property size extent: Qt.size(width, height)
            property point origin
            property size area: Qt.size(root.Window.width, root.Window.height)
            property color base: Theme.glass.base
            property color lightA: Theme.glass.lightA
            property color lightB: Theme.glass.lightB
            property color lightC: Theme.glass.lightC
            property color orbit: Theme.glass.orbit
            property color tint: root.raised ? Theme.glass.tintRaised : Theme.glass.tint
            fragmentShader: "shaders/glass.frag.qsb"
        }
        Connections { // its place changes with any of the items around it; this comes once per frame that is drawn, after the layout
            target: root.Window.window
            function onAfterAnimating() { glass.origin = root.mapToItem(null, 0, 0) }
        }
    }
}
