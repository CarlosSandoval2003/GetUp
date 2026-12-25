import QtQuick

// The name of GetUp. play(): the letters appear, a light follows the orbit and the star lands where it ends.
// The fractions are places in the pictures that scripts/brand-images.py makes.
Item {
    id: root
    implicitWidth: 360
    implicitHeight: width * 319 / 720
    property bool still: Theme.still
    function play() { if (!still) show.restart() }
    Accessible.role: Accessible.Graphic
    Accessible.name: "GetUp"

    Image { id: word; anchors.fill: parent; source: "images/logo-word.png"; mipmap: true }
    Item { // the middle of the orbit, tilted like it
        x: root.width * 0.5154
        y: root.height * 0.5693
        rotation: -12.69
        Image {
            id: glint
            property real angle: 200
            readonly property real a: angle * Math.PI / 180
            x: root.width * 0.4778 * Math.cos(a) - width / 2
            y: root.width * 0.1436 * Math.sin(a) - height / 2
            width: root.width * 0.12
            height: width
            opacity: 0
            source: "images/logo-glint.png"
        }
    }
    Image {
        id: star
        x: root.width * 0.8165
        y: root.height * -0.0081
        width: root.width * 0.1583
        height: root.height * 0.3896
        source: "images/logo-star.png"
        mipmap: true
    }
    SequentialAnimation {
        id: show
        PropertyAction { targets: [word, star]; property: "opacity"; value: 0 }
        NumberAnimation { target: word; property: "opacity"; to: 1; duration: 300; easing.type: Easing.OutCubic }
        ParallelAnimation {
            NumberAnimation { target: glint; property: "angle"; from: 200; to: -33; duration: 800; easing.type: Easing.InOutQuad }
            NumberAnimation { target: glint; property: "opacity"; from: 0; to: 1; duration: 150 }
        }
        ParallelAnimation {
            NumberAnimation { target: glint; property: "opacity"; to: 0; duration: 350 }
            NumberAnimation { target: star; property: "opacity"; to: 1; duration: 150 }
            NumberAnimation { target: star; property: "scale"; from: 0.4; to: 1; duration: 350; easing.type: Easing.OutBack; easing.overshoot: 1.2 }
        }
    }
}
