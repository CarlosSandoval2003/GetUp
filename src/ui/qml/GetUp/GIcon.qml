import QtQuick
import QtQuick.Shapes

// GetUp's own glyphs: a 16 x 16 grid, 1.5 stroke, round caps and joins. Decorative: the control that holds
// it carries the accessible name.
Shape {
    id: root
    property string name: ""
    property color color: Theme.textPrimary
    readonly property var paths: ({
        up: "M8 13 V3 M4 7 L8 3 L12 7",
        down: "M8 3 V13 M4 9 L8 13 L12 9",
        close: "M4 4 L12 12 M12 4 L4 12",
        chevron: "M4 6 L8 10 L12 6",
        check: "M3 8.5 L6.5 12 L13 4.5",
        eye: "M1.5 8 Q8 0.5 14.5 8 Q8 15.5 1.5 8 Z M6 8 A2 2 0 1 0 10 8 A2 2 0 1 0 6 8",
        eyeOff: "M1.5 8 Q8 0.5 14.5 8 Q8 15.5 1.5 8 Z M2.5 13.5 L13.5 2.5",
        lock: "M3.5 7 H12.5 V14 H3.5 Z M5.5 7 V5 A2.5 2.5 0 0 1 10.5 5 V7",
        unlock: "M3.5 7 H12.5 V14 H3.5 Z M5.5 7 V4.5 A2.5 2.5 0 0 1 10.5 4.5",
        mic: "M6 4 A2 2 0 0 1 10 4 V8 A2 2 0 0 1 6 8 Z M3.5 7.5 V8 A4.5 4.5 0 0 0 12.5 8 V7.5 M8 12.5 V14.5",
        micOff: "M6 4 A2 2 0 0 1 10 4 V8 A2 2 0 0 1 6 8 Z M3.5 7.5 V8 A4.5 4.5 0 0 0 12.5 8 V7.5 M8 12.5 V14.5 M2 14 L14 2",
        folder: "M2 12.5 V3.5 H6.5 L8 5.5 H14 V12.5 Z",
        busy: "M8 2 A6 6 0 1 1 2 8"
    })
    width: 16
    height: 16
    implicitWidth: 16
    implicitHeight: 16
    preferredRendererType: Shape.CurveRenderer
    Accessible.ignored: true
    ShapePath {
        strokeColor: root.color
        strokeWidth: 1.5
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        joinStyle: ShapePath.RoundJoin
        PathSvg { path: root.paths[root.name] || "" }
    }
    // The only looping animation: it shows work in progress and stands still with reduced motion.
    RotationAnimator on rotation {
        running: root.name === "busy" && root.visible && !Theme.still
        from: 0; to: 360; duration: 900; loops: Animation.Infinite
    }
}
