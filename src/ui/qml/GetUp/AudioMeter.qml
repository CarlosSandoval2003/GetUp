import QtQuick
import GetUp

// Stereo level meter on a fixed -60..0 dB scale, so the same bar length always means the same level.
// The bar is the post-fader magnitude; the thin tick holds the recent peak (instant rise, 1 s hold, then
// 12 dB/s fall). Feed it from the 30 Hz levels update; it draws nothing by itself between updates.
// Zone colors (below -18 dB, -18..-6, above -6) are paired with the numeric peak readout next to it.
Item {
    id: root
    property bool active: false   // the strip captures; otherwise the track stays empty
    property bool muted: false
    property string label: ""
    readonly property real minDb: -60
    property real magL: -100
    property real magR: -100
    property real heldL: -100
    property real heldR: -100
    readonly property real heldPeak: Math.max(heldL, heldR) // dB, -100 = silence
    property double lastFeed: 0
    property double holdL: 0
    property double holdR: 0

    implicitHeight: 18
    opacity: muted ? 0.45 : 1.0
    Accessible.role: Accessible.StaticText
    Accessible.name: label + " level" + (!active ? "" : heldPeak <= minDb ? ", silent" : ", about " + Math.round(heldPeak / 6) * 6 + " dB") // in steps, so that it does not change all the time

    function norm(db) { return Math.max(0, Math.min(1, (db - minDb) / -minDb)) }
    // Instant rise; hold 1 s; then fall 12 dB/s but never below the live peak.
    function held(peak, h, t, now, dt) {
        if (peak >= h) return { h: peak, t: now }
        return now - t > 1000 ? { h: Math.max(peak, h - dt * 0.012), t: t } : { h: h, t: t }
    }
    function feed(peakL, peakR, mL, mR) {
        const now = Date.now(), dt = lastFeed > 0 ? now - lastFeed : 0
        lastFeed = now
        magL = mL
        magR = mR
        const l = held(peakL, heldL, holdL, now, dt), r = held(peakR, heldR, holdR, now, dt)
        heldL = l.h; holdL = l.t
        heldR = r.h; holdR = r.t
    }
    function clear() { magL = magR = heldL = heldR = -100; lastFeed = 0 }

    Column {
        anchors.fill: parent
        spacing: 2
        Repeater {
            model: [ { m: root.magL, h: root.heldL }, { m: root.magR, h: root.heldR } ]
            delegate: Item {
                required property var modelData
                width: root.width
                height: (root.height - 2) / 2
                Rectangle { anchors.fill: parent; radius: 2; color: Theme.canvas; border.width: 1; border.color: Theme.borderSubtle }
                Item {
                    visible: root.active
                    height: parent.height
                    width: parent.width * root.norm(modelData.m)
                    clip: true
                    Rectangle { x: 0; width: parent.parent.width * 0.7; height: parent.height; color: Theme.success }
                    Rectangle { x: parent.parent.width * 0.7; width: parent.parent.width * 0.2; height: parent.height; color: Theme.warning }
                    Rectangle { x: parent.parent.width * 0.9; width: parent.parent.width * 0.1; height: parent.height; color: Theme.danger }
                }
                Rectangle {
                    visible: root.active && modelData.h > root.minDb
                    x: Math.min(parent.width - width, parent.width * root.norm(modelData.h))
                    width: 2
                    height: parent.height
                    color: Theme.textPrimary
                }
            }
        }
    }
}
