import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import GetUp

// Replays saved on this computer, newest first. The list only points at the files: it never moves or deletes one.
ColumnLayout {
    id: root
    property var studio: null
    signal converting() // one of them is on its way to MP4
    readonly property var clips: studio ? studio.clips : []
    function length(s) { return s < 60 ? Math.round(s) + " s" : Math.floor(Math.round(s) / 60) + " min " + Math.round(s) % 60 + " s" }
    onVisibleChanged: if (visible && studio) studio.refreshClips()
    spacing: Theme.space2

    Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: root.clips.length === 0 ? Theme.textSecondary : Theme.textTertiary
        font.pixelSize: root.clips.length === 0 ? Theme.fontBody : Theme.fontCaption
        text: root.clips.length === 0 ? "No replays yet. Choose Start replay, then Save replay right after something worth keeping."
                                      : "Newest first. If you move or delete a file yourself, you can take it off this list."
    }
    ListView {
        id: list
        objectName: "clipList"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: Theme.space1
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar { Accessible.ignored: true }
        model: root.clips.length
        delegate: Rectangle {
            id: row
            required property int index
            readonly property var clip: root.clips[index] || ({ name: "", path: "", created: "", seconds: 0, bytes: 0, missing: false })
            readonly property string status: clip.missing ? "Moved or deleted"
                                           : new Date(clip.created).toLocaleString(Qt.locale(), Locale.ShortFormat) + ", " + root.length(clip.seconds) + ", " + (clip.bytes / 1048576).toFixed(1) + " MB"
            width: list.width
            height: body.implicitHeight + Theme.space2 * 2
            radius: Theme.radiusMd
            color: Theme.surfaceRaised
            readonly property bool focused: play.activeFocus || action.activeFocus || convert.activeFocus
            onFocusedChanged: if (focused) list.positionViewAtIndex(index, ListView.Contain) // Tab goes on past the last one in view
            Accessible.role: Accessible.ListItem
            Accessible.name: clip.name + ", " + status
            RowLayout {
                id: body
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: Theme.space2
                spacing: Theme.space2
                GButton {
                    id: play
                    objectName: "clipPlay"
                    Layout.preferredWidth: 100
                    Layout.preferredHeight: 58 // 16:9 inside the outline
                    Layout.alignment: Qt.AlignTop
                    padding: 2
                    horizontalPadding: 2
                    enabled: !row.clip.missing
                    Accessible.name: "Play " + row.clip.name
                    onClicked: root.studio.playClip(row.clip.path)
                    contentItem: Item {
                        Image {
                            id: still
                            objectName: "clipPicture"
                            anchors.fill: parent
                            asynchronous: true
                            fillMode: Image.PreserveAspectFit
                            sourceSize: Qt.size(Math.ceil(width * Screen.devicePixelRatio), Math.ceil(height * Screen.devicePixelRatio))
                            // The date is there because the name of a deleted replay can be used again.
                            source: row.clip.missing || row.clip.path === "" ? "" : "image://clip/" + encodeURIComponent(row.clip.created) + "/" + encodeURIComponent(row.clip.path)
                        }
                        GIcon {
                            anchors.centerIn: parent
                            visible: still.status !== Image.Ready
                            name: "video"
                            color: Theme.textTertiary
                        }
                        Rectangle {
                            visible: play.enabled
                            anchors.left: parent.left
                            anchors.bottom: parent.bottom
                            anchors.margins: Theme.space1
                            width: 20
                            height: 20
                            radius: Theme.radiusSm
                            color: Theme.solid.surface // the picture under it can be of any colour
                            GIcon {
                                anchors.centerIn: parent
                                scale: 0.75
                                name: "play"
                            }
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    spacing: 0
                    Text {
                        Layout.fillWidth: true
                        text: row.clip.name
                        elide: Text.ElideMiddle // the date is at the start, the number of a second take at the end
                        color: Theme.textPrimary
                        font.pixelSize: Theme.fontBody
                        Accessible.ignored: true
                    }
                    Text {
                        Layout.fillWidth: true
                        text: row.status
                        wrapMode: Text.WordWrap
                        color: row.clip.missing ? Theme.warning : Theme.textSecondary
                        font.pixelSize: Theme.fontCaption
                        Accessible.ignored: true
                    }
                    RowLayout {
                        Layout.topMargin: Theme.space1
                        spacing: Theme.space1
                        GButton {
                            id: action
                            objectName: "clipAction"
                            glyph: row.clip.missing ? "close" : "folder"
                            Accessible.name: row.clip.missing ? "Remove " + row.clip.name + " from the list" : "Show " + row.clip.name + " in its folder"
                            onClicked: row.clip.missing ? root.studio.removeClip(row.clip.path) : root.studio.showClip(row.clip.path)
                        }
                        GButton {
                            id: convert
                            objectName: "clipConvert"
                            visible: !row.clip.missing && /\.mkv$/i.test(row.clip.path)
                            compact: true
                            text: "Convert"
                            Accessible.name: "Convert " + row.clip.name + " to MP4"
                            onClicked: {
                                const before = root.studio.conversions.length
                                root.studio.convertClip(row.clip.path)
                                if (root.studio.conversions.length > before) root.converting() // otherwise the status line says why not
                            }
                        }
                    }
                }
            }
        }
    }
    GButton {
        Layout.fillWidth: true
        text: "Open recording folder"
        enabled: root.studio !== null && root.studio.engineReady
        onClicked: root.studio.openRecordingFolder()
    }
}
