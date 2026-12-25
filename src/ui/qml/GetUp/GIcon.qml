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
        play: "M5 3 L13 8 L5 13 Z",
        folder: "M2 12.5 V3.5 H6.5 L8 5.5 H14 V12.5 Z",
        appearance: "M8 5.5 A2.5 2.5 0 1 1 8 10.5 A2.5 2.5 0 1 1 8 5.5 M8 1.5 V3 M8 13 V14.5 M1.5 8 H3 M13 8 H14.5 M3.4 3.4 L4.5 4.5 M11.5 11.5 L12.6 12.6 M3.4 12.6 L4.5 11.5 M11.5 4.5 L12.6 3.4",
        stream: "M8 8 V14 M5.2 10.8 A4 4 0 0 1 5.2 5.2 M10.8 5.2 A4 4 0 0 1 10.8 10.8 M3 13 A7 7 0 0 1 3 3 M13 3 A7 7 0 0 1 13 13",
        output: "M8 2 V10 M5 7 L8 10 L11 7 M2.5 10.5 V13.5 H13.5 V10.5",
        audio: "M2 6 H4.5 L8 3 V13 L4.5 10 H2 Z M10.5 6 A3 3 0 0 1 10.5 10 M12.5 4 A5.7 5.7 0 0 1 12.5 12",
        video: "M2 3 H14 V11 H2 Z M5.5 14 H10.5 M8 11 V14",
        hotkeys: "M1.5 4 H14.5 V12 H1.5 Z M4.3 7 H4.5 M7.9 7 H8.1 M11.5 7 H11.7 M5.5 9.5 H10.5",
        accessibility: "M8 1.8 A1.2 1.2 0 1 1 8 4.2 A1.2 1.2 0 1 1 8 1.8 M3 5.8 L6.5 6.8 H9.5 L13 5.8 M6.5 6.8 V10 L5 14 M9.5 6.8 V10 L11 14 M6.5 10 H9.5",
        advanced: "M2 4.5 H9 M12 4.5 H14 M10.5 3 V6 M2 11.5 H4 M7 11.5 H14 M5.5 10 V13",
        search: "M7 2 A4.8 4.8 0 1 1 7 11.6 A4.8 4.8 0 1 1 7 2 M10.5 10.3 L14 13.8",
        settings: "M8 5.8 A2.2 2.2 0 1 1 8 10.2 A2.2 2.2 0 1 1 8 5.8 M6.9 1.8 H9.1 L9.5 3.6 L11.1 4.5 L12.8 3.9 L13.9 5.8 L12.5 7.1 V8.9 L13.9 10.2 L12.8 12.1 L11.1 11.5 L9.5 12.4 L9.1 14.2 H6.9 L6.5 12.4 L4.9 11.5 L3.2 12.1 L2.1 10.2 L3.5 8.9 V7.1 L2.1 5.8 L3.2 3.9 L4.9 4.5 L6.5 3.6 Z",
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
