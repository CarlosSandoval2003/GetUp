import QtQuick
import GetUp

// How the computer keeps up, once a second. One line: what does not fit is left out, from the end.
Flow {
    id: root
    property var studio: null
    property var s: ({})
    readonly property bool known: s.fps !== undefined
    readonly property bool losing: known && s.lost * 100 > s.frames // more than 1 in 100
    function number(v) { return Math.abs(v - Math.round(v)) < 0.005 ? String(Math.round(v)) : v.toFixed(2) }
    spacing: Theme.space4
    height: Theme.fontCaption + Theme.space2
    clip: true
    Timer {
        interval: 1000
        repeat: true
        triggeredOnStart: true
        running: root.studio !== null && root.studio.engineReady
        onTriggered: root.s = root.studio.stats()
    }
    component Entry: Text {
        property bool bad: false
        visible: root.known && text !== ""
        color: bad ? Theme.warning : Theme.textSecondary
        font.pixelSize: Theme.fontCaption
        font.features: { "tnum": 1 }
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }
    Entry {
        objectName: "statsLost"
        bad: root.losing
        text: !root.known || root.s.lost < 0 ? "" : root.s.lost === 0 ? "No frames lost"
            : "Lost " + root.s.lost + " of " + root.s.frames + " frames (" + (root.s.lost / Math.max(1, root.s.frames) * 100).toFixed(1) + "%)"
    }
    Entry {
        objectName: "statsFps"
        readonly property bool slow: root.known && root.s.fps < root.s.targetFps * 0.99
        bad: root.known && root.s.fps < root.s.targetFps * 0.95
        text: !root.known || root.s.fps <= 0 ? "" : (slow ? root.s.fps.toFixed(1) + " of " : "") + root.number(root.s.targetFps) + " fps"
    }
    Entry {
        bad: root.known && root.s.cpu >= 95
        text: root.known && root.s.cpu >= 0 ? "Computer " + Math.round(root.s.cpu) + "% CPU" : ""
    }
    Entry {
        objectName: "statsOwn"
        text: root.known && root.s.cpu >= 0 ? "GetUp " + root.s.ownCpu.toFixed(1) + "% CPU, " + Math.round(root.s.memoryMb) + " MB" : ""
    }
    Entry {
        bad: root.studio !== null && root.studio.recording.lowSpace === true
        text: root.known && root.s.freeGb >= 0 ? root.s.freeGb.toFixed(1) + " GB free for recordings" : ""
    }
    Entry {
        bad: root.known && root.s.frameMs > root.s.budgetMs * 0.9
        text: root.known ? "Frame drawn in " + root.s.frameMs.toFixed(1) + " of " + root.s.budgetMs.toFixed(1) + " ms" : ""
    }
}
