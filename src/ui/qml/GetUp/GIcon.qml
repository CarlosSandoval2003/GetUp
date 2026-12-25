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
        plus: "M8 3 V13 M3 8 H13",
        copy: "M7 5.5 H12 A1.5 1.5 0 0 1 13.5 7 V12 A1.5 1.5 0 0 1 12 13.5 H7 A1.5 1.5 0 0 1 5.5 12 V7 A1.5 1.5 0 0 1 7 5.5 Z M10.5 2.5 H4 A1.5 1.5 0 0 0 2.5 4 V10.5",
        rename: "M3 13 L3.6 10.2 L10.9 2.9 A1.3 1.3 0 0 1 13.1 5.1 L5.8 12.4 Z M9.4 4.4 L11.6 6.6",
        trash: "M2.5 4.5 H13.5 M6 4.5 V3 A1 1 0 0 1 7 2 H9 A1 1 0 0 1 10 3 V4.5 M4 4.5 L4.6 13 A1 1 0 0 0 5.6 14 H10.4 A1 1 0 0 0 11.4 13 L12 4.5 M6.8 7.5 V11 M9.2 7.5 V11",
        undo: "M5.5 2.5 L2.5 5.5 L5.5 8.5 M2.5 5.5 H9.5 A4 4 0 0 1 9.5 13.5 H6",
        redo: "M10.5 2.5 L13.5 5.5 L10.5 8.5 M13.5 5.5 H6.5 A4 4 0 0 0 6.5 13.5 H10",
        record: "M8 3.5 A4.5 4.5 0 1 1 8 12.5 A4.5 4.5 0 1 1 8 3.5 Z",
        stop: "M4.5 4.5 H11.5 V11.5 H4.5 Z",
        pause: "M5.5 4 V12 M10.5 4 V12",
        replay: "M2.5 8 A5.5 5.5 0 1 0 4.4 3.9 M4.4 1.3 V3.9 H7 M7 6.2 L10 8 L7 9.8 Z",
        phone: "M5.5 1.5 H10.5 A1.5 1.5 0 0 1 12 3 V13 A1.5 1.5 0 0 1 10.5 14.5 H5.5 A1.5 1.5 0 0 1 4 13 V3 A1.5 1.5 0 0 1 5.5 1.5 Z M7 12.2 H9",
        window: "M3 3 H13 A1 1 0 0 1 14 4 V12 A1 1 0 0 1 13 13 H3 A1 1 0 0 1 2 12 V4 A1 1 0 0 1 3 3 Z M2 6.2 H14",
        camera: "M3 4 H9.5 A1 1 0 0 1 10.5 5 V11 A1 1 0 0 1 9.5 12 H3 A1 1 0 0 1 2 11 V5 A1 1 0 0 1 3 4 Z M10.5 7.2 L14 5.2 V10.8 L10.5 8.8",
        game: "M5 4.5 H11 A3.5 3.5 0 0 1 14.4 8.8 L13.9 11.2 A1.5 1.5 0 0 1 11.3 11.9 L9.8 10.5 H6.2 L4.7 11.9 A1.5 1.5 0 0 1 2.1 11.2 L1.6 8.8 A3.5 3.5 0 0 1 5 4.5 Z M5.4 6.4 V8.6 M4.3 7.5 H6.5 M10.7 7.5 H10.9",
        image: "M3 3 H13 A1 1 0 0 1 14 4 V12 A1 1 0 0 1 13 13 H3 A1 1 0 0 1 2 12 V4 A1 1 0 0 1 3 3 Z M2.4 11.6 L6 8 L9 11 L10.8 9.2 L13.6 12 M10.8 6 H11",
        media: "M3 3 H13 A1 1 0 0 1 14 4 V12 A1 1 0 0 1 13 13 H3 A1 1 0 0 1 2 12 V4 A1 1 0 0 1 3 3 Z M6.8 5.8 L10.2 8 L6.8 10.2 Z",
        text: "M3.5 4.5 V3 H12.5 V4.5 M8 3 V13 M6.3 13 H9.7",
        color: "M8 2 C8 2 3.5 7 3.5 9.8 A4.5 4.5 0 0 0 12.5 9.8 C12.5 7 8 2 8 2 Z",
        studio: "M2 4 H6.8 V12 H2 Z M9.2 4 H14 V12 H9.2 Z",
        swap: "M2.5 5 H13 M10.5 2.5 L13 5 L10.5 7.5 M13.5 11 H3 M5.5 8.5 L3 11 L5.5 13.5",
        choose: "M5 6 L8 3 L11 6 M5 10 L8 13 L11 10",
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
        fillColor: root.name === "record" || root.name === "stop" ? root.color : "transparent"
        capStyle: ShapePath.RoundCap
        joinStyle: ShapePath.RoundJoin
        PathSvg { path: root.paths[root.name] || "" }
    }
    // The only looping animation: it shows work in progress and stands still with reduced motion.
    RotationAnimator on rotation {
        running: root.name === "busy" && root.visible && !Theme.still
        from: 0; to: 360; duration: 900; loops: Animation.Infinite
        onStopped: Qt.callLater(() => { if (root.name !== "busy") root.rotation = 0 }) // the glyph that comes next stands straight
    }
}
