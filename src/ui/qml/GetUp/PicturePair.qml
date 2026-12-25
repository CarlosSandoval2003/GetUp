import QtQuick
import QtQuick.Layouts

// The picture of the preview or of the program: the horizontal one, the vertical one, or both side by side and equally tall. What is put
// inside goes in the frame of the horizontal one, which is also there while there is no picture to show.
RowLayout {
    id: root
    required property string name // "preview" | "program"
    property bool live: true
    property bool wide: true
    property bool tall: false
    property real ratio: 16 / 9 // of the horizontal picture
    property string edited: "" // "horizontal" | "vertical": marked while both are there
    readonly property bool both: live && wide && tall
    default property alias texts: wideFrame.data
    signal menuRequested(Item over, real x, real y)

    spacing: Theme.space2

    component Frame: Rectangle {
        property bool marked: false
        Layout.fillHeight: true
        radius: Theme.radiusLg
        color: Theme.canvas
        border.width: marked ? 2 : 1
        border.color: marked ? Theme.accent : Theme.borderSubtle
        clip: true
    }
    // The native child windows paint above QML, so they are hidden for the texts to show.
    Frame {
        id: wideFrame
        visible: root.wide || !root.live
        Layout.fillWidth: true
        marked: root.both && root.edited === "horizontal"
        PreviewHost {
            objectName: root.name + "Host"
            title: "Picture of the " + root.name + (root.tall ? ", horizontal" : "")
            bars: Theme.previewBars
            visible: root.live && root.wide
            anchors.fill: parent
            anchors.margins: root.both ? 2 : 1
            onMenuRequested: (x, y) => root.menuRequested(this, x, y)
        }
    }
    Frame {
        visible: root.live && root.tall
        Layout.fillWidth: !root.both
        Layout.preferredWidth: Math.min(height * 9 / 16, root.width / (1 + root.ratio * 16 / 9))
        marked: root.both && root.edited === "vertical"
        PreviewHost {
            objectName: root.name + "Tall"
            title: "Picture of the " + root.name + ", vertical"
            bars: Theme.previewBars
            visible: root.live && root.tall
            anchors.fill: parent
            anchors.margins: root.both ? 2 : 1
            onMenuRequested: (x, y) => root.menuRequested(this, x, y)
        }
    }
}
