import QtQuick
import GetUp

// Asked by Go live when it cannot simply do it: a ticked destination is not ready, the streams do not fit in the upload that the user
// gave, or they need more encodings than the processor may do in time. Nothing is on the air until one of the answers says so, and no
// setting changes unless its button says to which value.
GDialog {
    id: root
    property var studio: null
    signal configure(string id) // open the settings of that destination, "" for all of them
    signal encoderAsked()

    readonly property var plan: studio ? studio.streamPlan : ({ count: 0, unready: [], fit: "unknown", fitKbps: 0, uploadText: "", crowded: false, oneKbps: 0, encodingText: "" })
    readonly property bool partial: plan.unready.length > 0 && plan.count > 0 // with none ready there is nothing to choose: Go live says why
    readonly property bool tooMuch: plan.fit === "no"
    readonly property bool needed: partial || tooMuch || plan.crowded
    readonly property int kbps: tooMuch ? plan.fitKbps : plan.crowded ? plan.oneKbps : 0 // what would solve it
    function ask() { open(cancel) }
    function go(kbps) {
        const without = partial
        close()
        if (kbps > 0) studio.limitStreams(kbps)
        studio.startStreaming(without)
    }

    title: "Go live"
    heading: "Before you go live"
    reasons: plan.unready.map(d => d.name + " is not ready. " + d.problem).concat(tooMuch ? [plan.uploadText] : [], plan.crowded ? [plan.encodingText] : [])

    GDialog.Choice {
        objectName: "goLiveCorrect"
        visible: root.partial
        primary: true
        text: root.partial ? "Correct " + root.plan.unready[0].name : ""
        onClicked: { const id = root.plan.unready[0].id; root.close(); root.configure(id) }
    }
    GDialog.Choice {
        objectName: "goLiveLower"
        visible: root.kbps > 0
        primary: !root.partial
        text: (root.tooMuch ? "Lower the video to " + root.kbps + " kbps" : "Use " + root.kbps + " kbps for all") + " and go live" + (root.partial ? " without " + (root.plan.unready.length > 1 ? "them" : "it") : "")
        onClicked: root.go(root.kbps)
    }
    GDialog.Choice { // a horizontal and a vertical picture are two encodings whatever their bitrate is
        objectName: "goLiveEncoder"
        visible: root.plan.crowded && root.kbps === 0 && !root.partial
        primary: true
        text: "Choose another encoder"
        onClicked: { root.close(); root.encoderAsked() }
    }
    GDialog.Choice {
        objectName: "goLiveAnyway"
        text: "Go live " + (root.partial ? "without " + (root.plan.unready.length > 1 ? "them" : root.plan.unready[0].name) : "anyway")
        onClicked: root.go(0)
    }
    GDialog.Choice {
        objectName: "goLiveChoose"
        visible: !root.partial && root.plan.count > 1
        text: "Choose destinations"
        onClicked: { root.close(); root.configure("") }
    }
    GDialog.Choice {
        id: cancel
        objectName: "goLiveCancel"
        text: "Cancel"
        onClicked: root.close()
    }
}
