import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import GetUp

// Filters of one owner: a source in the scene (ownerId = item id) or a mixer input ("audio:<key>").
ColumnLayout {
    id: root
    property var studio: null
    property string ownerId: ""
    property string emptyText: "No filters. They apply to this source in every scene, from the top down."
    property var filterList: []
    property string openFilter: ""
    spacing: Theme.space2

    function reload() { filterList = ownerId !== "" && studio ? studio.filters(ownerId) : [] }
    function filterOp(fn) { fn(); reload() }
    onOwnerIdChanged: { openFilter = ""; reload() }
    onStudioChanged: reload()
    onVisibleChanged: if (visible) reload()
    Component.onCompleted: reload()
    Connections {
        target: root.studio
        function onLibraryChanged() { root.reload() } // another collection brings its own filters
    }

        Text {
            text: "Filters"
            color: Theme.textPrimary
            font.pixelSize: Theme.fontBody
            font.weight: Font.DemiBold
            Layout.topMargin: Theme.space2
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Text {
            visible: root.filterList.length === 0
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.textSecondary
            font.pixelSize: Theme.fontCaption
            text: root.emptyText
        }
        Repeater {
            model: root.filterList
            delegate: ColumnLayout {
                id: frow
                required property var modelData
                required property int index
                readonly property bool open: root.openFilter === modelData.id
                Layout.fillWidth: true
                spacing: Theme.space1
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: Theme.controlHeight + Theme.space2
                    radius: Theme.radiusMd
                    color: frow.open ? Theme.surfaceSelected : Theme.surfaceRaised
                    border.width: toggle.activeFocus ? 2 : 0
                    border.color: Theme.accent
                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: Theme.space1
                        spacing: Theme.space1
                        Text {
                            id: toggle
                            Layout.fillWidth: true
                            Layout.leftMargin: Theme.space1
                            text: frow.modelData.name + (frow.modelData.audio ? "  \u00b7 audio" : "")
                            elide: Text.ElideRight
                            color: frow.modelData.enabled ? Theme.textPrimary : Theme.textTertiary
                            font.pixelSize: Theme.fontBody
                            activeFocusOnTab: true
                            Keys.onReturnPressed: root.openFilter = frow.open ? "" : frow.modelData.id
                            Keys.onSpacePressed: root.openFilter = frow.open ? "" : frow.modelData.id
                            Accessible.role: Accessible.Button
                            Accessible.name: frow.modelData.name + ", filter " + (frow.index + 1) + " of " + root.filterList.length
                            Accessible.description: frow.open ? "Hides its settings" : "Shows its settings"
                            MouseArea { anchors.fill: parent; onClicked: root.openFilter = frow.open ? "" : frow.modelData.id }
                        }
                        GButton { glyph: "up"; enabled: frow.index > 0; Accessible.name: "Apply " + frow.modelData.name + " earlier"; onClicked: root.filterOp(() => root.studio.moveFilter(frow.modelData.id, -1)) }
                        GButton { glyph: "down"; enabled: frow.index < root.filterList.length - 1; Accessible.name: "Apply " + frow.modelData.name + " later"; onClicked: root.filterOp(() => root.studio.moveFilter(frow.modelData.id, 1)) }
                        GButton {
                            compact: true
                            text: frow.modelData.enabled ? "On" : "Off"
                            selected: frow.modelData.enabled
                            Accessible.name: (frow.modelData.enabled ? "Turn off " : "Turn on ") + frow.modelData.name
                            onClicked: root.filterOp(() => root.studio.setFilterEnabled(frow.modelData.id, !frow.modelData.enabled))
                        }
                        GButton { glyph: "close"; danger: true; Accessible.name: "Remove filter " + frow.modelData.name; onClicked: root.filterOp(() => root.studio.removeFilter(frow.modelData.id)) }
                    }
                }
                GField {
                    visible: frow.open
                    Layout.fillWidth: true
                    label: "Filter name"
                    value: frow.modelData.name
                    onCommitted: (v) => root.filterOp(() => root.studio.renameFilter(frow.modelData.id, v))
                }
                PropertyEditor {
                    visible: frow.open
                    Layout.fillWidth: true
                    emptyText: "This filter has no settings."
                    props: frow.open ? root.studio.filterProperties(frow.modelData.id) : []
                    onEdited: (name, value) => { root.studio.setFilterProperty(frow.modelData.id, name, String(value)); props = root.studio.filterProperties(frow.modelData.id) }
                }
                GButton {
                    visible: frow.open
                    text: "Reset to defaults"
                    Accessible.name: "Reset " + frow.modelData.name + " to defaults"
                    onClicked: root.filterOp(() => root.studio.resetFilter(frow.modelData.id))
                }
            }
        }
        Text { text: "Add filter"; color: Theme.textSecondary; font.pixelSize: Theme.fontCaption; Layout.topMargin: Theme.space1 }
        GCombo {
            Layout.fillWidth: true
            Accessible.name: "Add filter"
            current: ""
            model: root.studio && root.ownerId !== "" ? [{ label: "Choose a filter\u2026", value: "", disabled: true }].concat(root.studio.filterTypes(root.ownerId).map(t => ({ label: t.name + (t.audio ? " (audio)" : ""), value: t.id }))) : []
            onPicked: (v) => {
                if (v === "") return
                for (const t of root.studio.filterTypes(root.ownerId))
                    if (t.id === v) { root.studio.addFilter(root.ownerId, v, t.name); break }
                root.reload()
            }
        }
}
