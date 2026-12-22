import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts

// Scene collections and profiles: pick, create, duplicate, rename, delete, export, import.
// A collection is the scenes, sources and mixer; a profile is the recording and stream settings (the stream key
// belongs to its profile and is never exported). Inline, not a popup: the native preview window would cover a popup.
ColumnLayout {
    id: root
    property var studio: null
    property string kind: "collection" // collection | profile
    property string nameText: ""
    property bool confirmDelete: false
    readonly property var entries: studio ? (kind === "profile" ? studio.profiles : studio.collections) : []
    readonly property string activeId: { for (const e of entries) if (e.active) return e.id; return "" }
    readonly property string activeName: { for (const e of entries) if (e.active) return e.name; return "" }
    readonly property bool busy: studio ? (studio.recording.state !== "idle" || studio.streaming.state !== "idle") : false
    spacing: Theme.space2
    onKindChanged: confirmDelete = false
    onActiveIdChanged: confirmDelete = false

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.space1
        GButton { Layout.fillWidth: true; text: "Scenes"; selected: root.kind === "collection"; Accessible.name: "Scene collections"; onClicked: root.kind = "collection" }
        GButton { Layout.fillWidth: true; text: "Profiles"; selected: root.kind === "profile"; Accessible.name: "Profiles"; onClicked: root.kind = "profile" }
    }
    Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.textTertiary
        font.pixelSize: Theme.fontCaption
        text: root.kind === "profile" ? "A profile holds the recording and stream settings and its own stream key."
                                      : "A scene set holds your scenes, sources and mixer."
    }
    ListView {
        id: list
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 60
        clip: true
        spacing: Theme.space1
        model: root.entries
        activeFocusOnTab: true
        delegate: Rectangle {
            required property var modelData
            width: list.width
            height: Theme.controlHeight + Theme.space1
            radius: Theme.radiusMd
            color: modelData.active ? Theme.surfaceSelected : rowMouse.containsMouse ? Theme.surfaceRaised : "transparent"
            border.width: activeFocus ? 2 : 0
            border.color: Theme.accent
            activeFocusOnTab: true
            Keys.onReturnPressed: root.studio.librarySwitch(root.kind, modelData.id)
            Keys.onSpacePressed: root.studio.librarySwitch(root.kind, modelData.id)
            Text {
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: parent.left
                anchors.right: tag.left
                anchors.margins: Theme.space2
                text: modelData.name
                elide: Text.ElideRight
                color: Theme.textPrimary
                font.pixelSize: Theme.fontBody
            }
            Text {
                id: tag
                visible: modelData.active
                anchors.verticalCenter: parent.verticalCenter
                anchors.right: parent.right
                anchors.margins: Theme.space2
                text: "In use"
                color: Theme.accent
                font.pixelSize: Theme.fontCaption
            }
            MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; onClicked: root.studio.librarySwitch(root.kind, modelData.id) }
            Accessible.role: Accessible.RadioButton
            Accessible.name: modelData.name + (modelData.active ? ", in use" : "")
            Accessible.checked: modelData.active
            Accessible.onPressAction: root.studio.librarySwitch(root.kind, modelData.id)
        }
    }
    Text {
        visible: root.busy
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Theme.warning
        font.pixelSize: Theme.fontCaption
        text: "Stop the recording and the stream to switch or delete."
    }
    GField {
        Layout.fillWidth: true
        label: "Name"
        value: root.nameText
        onCommitted: (v) => root.nameText = v
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.space1
        GButton { Layout.fillWidth: true; text: "New"; enabled: !root.busy; onClicked: root.studio.libraryCreate(root.kind, root.nameText) }
        GButton { Layout.fillWidth: true; text: "Copy"; onClicked: root.studio.libraryDuplicate(root.kind, root.activeId, root.nameText) }
        GButton { Layout.fillWidth: true; text: "Rename"; onClicked: root.studio.libraryRename(root.kind, root.activeId, root.nameText) }
    }
    GButton {
        Layout.fillWidth: true
        enabled: !root.busy && root.entries.length > 1
        text: root.confirmDelete ? "Confirm: delete '" + root.activeName + "'" : "Delete"
        Accessible.name: root.confirmDelete ? "Confirm delete " + root.activeName : "Delete " + root.activeName
        onClicked: {
            if (root.confirmDelete) { root.confirmDelete = false; root.studio.libraryDelete(root.kind, root.activeId) }
            else root.confirmDelete = true
        }
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.space1
        GButton { Layout.fillWidth: true; text: "Export…"; enabled: root.activeId !== ""; Accessible.name: "Export " + root.activeName; onClicked: { exportDialog.currentFile = root.studio.suggestedExportUrl(root.kind, root.activeId); exportDialog.open() } }
        GButton { Layout.fillWidth: true; text: "Import…"; Accessible.name: "Import from file"; onClicked: importDialog.open() }
    }
    FileDialog {
        id: exportDialog
        objectName: "exportDialog"
        title: "Export " + root.activeName
        fileMode: FileDialog.SaveFile
        defaultSuffix: "json"
        nameFilters: ["GetUp documents (*.json)"]
        onAccepted: root.studio.libraryExport(root.kind, root.activeId, selectedFile.toString())
    }
    FileDialog {
        id: importDialog
        objectName: "importDialog"
        title: root.kind === "profile" ? "Import a profile" : "Import a scene set"
        fileMode: FileDialog.OpenFile
        nameFilters: ["GetUp documents (*.json)"]
        onAccepted: root.studio.libraryImport(root.kind, selectedFile.toString())
    }
}
