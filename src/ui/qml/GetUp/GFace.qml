import QtQuick

// The body of a control, in both styles: a button, the thumb of a switch or of a slider, the track of a group.
ShaderEffect {
    property real radius: Theme.radiusLg // a capsule when it is half the height or more
    property color fillA: Theme.control
    property color fillB: fillA // the right end, when it is a gradient
    property color rim: Theme.rim
    property real line: 1
    property real even: Theme.highContrast ? 1 : 0
    property real sheen: Theme.sheen
    property color shadow: Theme.controlShadow
    property real bleed: 0 // how far the shadow reaches; it is drawn outside the item
    property size extent: Qt.size(width, height)
    vertexShader: "shaders/face.vert.qsb"
    fragmentShader: "shaders/face.frag.qsb"
}
