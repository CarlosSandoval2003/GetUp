import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import GetUp

// A page of Settings: titled groups of rows, the label on the left and its control on the right. Scrolls when the window is short.
Flickable {
    id: root
    property var studio: null
    // Why a group cannot change now, "" when it can. A running output keeps the settings it started with, so editing them would only mislead.
    readonly property string recordingLock: studio && (studio.recording.state !== "idle" || studio.replay.state !== "idle") ? "Recording or replay buffer in progress: stop it to change these settings." : ""
    readonly property string streamLock: studio && studio.streaming.state !== "idle" ? "Streaming: stop the stream to change these settings." : ""
    default property alias groups: col.data

    component Group: ColumnLayout {
        id: group
        property string title: ""
        property string lock: ""
        enabled: lock === ""
        Layout.fillWidth: true
        spacing: Theme.space2
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space3
            Text {
                text: group.title
                color: Theme.textPrimary
                font.pixelSize: Theme.fontBody
                font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Theme.borderSubtle }
        }
        Note { objectName: "lockNote"; visible: text !== ""; Layout.leftMargin: 0; color: Theme.warning; text: group.lock }
    }
    component Entry: RowLayout { // any control; give the control its own Accessible.name
        id: entry
        property string label: ""
        property string also: "" // other words people look for it with; the search reads the label, the choices and the notes by itself
        Layout.fillWidth: true
        spacing: Theme.space3
        Text {
            Layout.preferredWidth: Theme.formLabel
            Layout.preferredHeight: Theme.controlHeight
            Layout.alignment: Qt.AlignTop
            horizontalAlignment: Text.AlignRight
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
            opacity: entry.enabled ? 1 : 0.6 // like the label of a GField
            text: entry.label
            color: Theme.textSecondary
            font.pixelSize: Theme.fontControl
            Accessible.ignored: true
        }
    }
    component Field: GField { Layout.fillWidth: true; labelWidth: Theme.formLabel }
    component Check: GCheck { Layout.fillWidth: true; Layout.leftMargin: Theme.formLabel + Theme.space3 }
    component Note: Text {
        Layout.fillWidth: true
        Layout.leftMargin: Theme.formLabel + Theme.space3
        wrapMode: Text.Wrap
        color: Theme.textTertiary
        font.pixelSize: Theme.fontCaption
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }

    Layout.fillWidth: true
    Layout.fillHeight: true
    clip: true
    contentWidth: width
    contentHeight: col.implicitHeight
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar { Accessible.ignored: true; policy: root.height > 0 && root.contentHeight > root.height ? ScrollBar.AlwaysOn : ScrollBar.AsNeeded } // says that there is more below
    onVisibleChanged: if (visible) contentY = 0
    readonly property Item focused: Window.activeFocusItem
    onFocusedChanged: { // the keyboard can reach a control that is scrolled away
        let at = focused
        while (at && at !== col) at = at.parent
        if (at) reveal(focused)
    }
    function reveal(item) {
        const y = item.mapToItem(col, 0, 0).y
        contentY = Math.max(0, Math.min(y - Theme.controlHeight, Math.max(contentY, y + item.height - height))) // with the title above it
    }
    ColumnLayout {
        id: col
        width: root.width - Theme.space3 // room for the scroll bar
        spacing: Theme.space6
    }
}
