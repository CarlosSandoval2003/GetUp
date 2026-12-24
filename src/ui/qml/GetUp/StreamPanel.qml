import QtQuick
import QtQuick.Layouts
import GetUp

// Where the stream goes: one destination, or a list of them that start and stop on their own, and the settings of the selected one. The page
// only knows whether a stream key is saved (encrypted for this Windows user, outside the profile file); it gets the key itself only while the user asks to see it.
SettingsPage {
    id: root
    readonly property var s: studio ? studio.streamSettings : ({})
    readonly property var list: studio ? studio.destinations : []
    readonly property bool several: list.length > 1
    readonly property var st: list.find(d => d.selected) || ({ id: "", name: "", state: "idle", outcome: "", error: "" })
    property bool confirmRemove: false
    readonly property string selectedId: st.id
    onSelectedIdChanged: { hideKey(); confirmRemove = false }
    function choose(id) { // the focus leaves the form first, so that what is being typed goes to the destination it was typed for
        root.forceActiveFocus()
        studio.selectDestination(id)
    }
    function set(key, v) { hideKey(); studio.setStreamSetting(key, v) }
    property string shownKey: ""
    function hideKey() { shownKey = "" }
    readonly property bool onScreen: visible && Window.visibility !== Window.Hidden && Window.visibility !== Window.Minimized
    readonly property bool inUse: Window.activeFocusItem !== null // not Window.active, which stays true while the main window is in use
    onOnScreenChanged: hideKey()
    onInUseChanged: hideKey()
    onShownKeyChanged: if (shownKey === "") uncover.restart(); else uncover.stop()
    Timer { running: root.shownKey !== ""; interval: 20000; onTriggered: root.hideKey() }
    Timer { id: uncover; interval: 300; onTriggered: root.studio.concealStreamKey(root.Window.window) } // captures see the window again once the key is off the screen

    SettingsPage.Note {
        objectName: "streamError"
        visible: !root.several && root.st.outcome === "failed"
        Layout.leftMargin: 0
        color: Theme.danger
        font.pixelSize: Theme.fontControl
        text: "The last stream failed. " + root.st.error
    }
    SettingsPage.Group {
        visible: root.several
        title: "Destinations"
        Repeater {
            model: root.list.length
            delegate: Rectangle {
                id: row
                required property int index
                readonly property var d: root.list[index] || ({ id: "", name: "", state: "idle", outcome: "", text: "", problem: "", enabled: false, selected: false, kbps: 0, dropped: 0 })
                readonly property bool on: d.state !== "idle"
                objectName: "destination" + index
                Layout.fillWidth: true
                implicitHeight: body.implicitHeight + Theme.space2 * 2
                radius: Theme.radiusMd
                color: d.selected ? Theme.surfaceSelected : Theme.surfaceRaised
                Accessible.role: Accessible.ListItem
                Accessible.name: d.name + ", " + status.text
                RowLayout {
                    id: body
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: Theme.space2
                    spacing: Theme.space2
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0
                        GCheck {
                            id: tick
                            Layout.fillWidth: true
                            text: row.d.name
                            checked: row.d.enabled
                            Accessible.name: "Go live starts " + row.d.name
                            onClicked: { root.studio.enableDestination(row.d.id, checked); checked = Qt.binding(() => row.d.enabled) }
                        }
                        Text {
                            id: status
                            objectName: "destinationStatus" + row.index
                            Layout.fillWidth: true
                            Layout.leftMargin: tick.leftPadding + tick.indicator.width + Theme.space2 // under the name
                            wrapMode: Text.Wrap
                            color: row.d.outcome === "failed" ? Theme.danger : row.on ? (row.d.state === "live" ? Theme.textPrimary : Theme.warning) : row.d.problem !== "" ? Theme.warning : Theme.textSecondary
                            font.pixelSize: Theme.fontCaption
                            font.features: { "tnum": 1 }
                            text: row.d.state === "live" ? row.d.text + "  " + Math.round(row.d.kbps) + " kbps  dropped " + row.d.dropped
                                : row.on || row.d.outcome === "failed" ? row.d.text : row.d.problem !== "" ? "Not ready. " + row.d.problem : row.d.text || "Ready"
                            Accessible.ignored: true
                        }
                    }
                    GButton {
                        objectName: "destinationEdit" + row.index
                        Layout.alignment: Qt.AlignVCenter
                        text: "Edit"
                        selected: row.d.selected
                        Accessible.name: "Edit " + row.d.name
                        Accessible.description: selected ? "Selected" : ""
                        onClicked: root.choose(row.d.id)
                    }
                    GButton {
                        objectName: "destinationSwitch" + row.index
                        Layout.alignment: Qt.AlignVCenter
                        Layout.preferredWidth: 88 // the same for Start, Stop and busy
                        enabled: root.studio !== null && root.studio.engineReady && row.d.state !== "stopping"
                        text: row.on ? "Stop" : "Start"
                        danger: row.on
                        busy: row.on && row.d.state !== "live"
                        Accessible.name: (row.on ? "Stop sending to " : "Start sending to ") + row.d.name
                        onClicked: row.on ? root.studio.stopDestination(row.d.id) : root.studio.startDestination(row.d.id)
                    }
                }
            }
        }
        SettingsPage.Note { Layout.leftMargin: 0; text: "Go live starts the ticked ones together. Each has its own connection: if one drops, the others go on." }
    }
    SettingsPage.Group {
        title: root.several ? root.st.name : "Destination"
        lock: root.st.state !== "idle" ? root.streamLock : "" // the others may go on: one that failed is corrected meanwhile
        SettingsPage.Field {
            objectName: "destinationName"
            visible: root.several
            label: "Name"
            value: root.s.name !== undefined ? root.s.name : ""
            onCommitted: (v) => root.set("name", v)
        }
        SettingsPage.Entry {
            label: "Service"
            GCombo {
                id: service
                Layout.fillWidth: true
                current: root.s.service !== undefined ? root.s.service : ""
                model: [{ label: "Custom server", value: "" }].concat((root.studio ? root.studio.streamServices : []).map(n => ({ label: n, value: n })))
                Accessible.name: "Service"
                onPicked: (v) => root.set("service", v)
            }
        }
        SettingsPage.Field {
            visible: !root.s.service
            label: "Server address"
            value: root.s.server !== undefined ? root.s.server : ""
            onCommitted: (v) => root.set("server", v)
        }
        SettingsPage.Entry {
            visible: !!root.s.service
            label: "Server"
            GCombo {
                Layout.fillWidth: true
                current: root.s.server !== undefined ? root.s.server : ""
                model: root.studio ? root.studio.streamServers : []
                Accessible.name: "Server"
                onPicked: (v) => root.set("server", v)
            }
        }
        SettingsPage.Note {
            visible: !!root.s.serverHidden
            text: "The part after \"?\" is hidden and saved encrypted. To change the address, type all of it."
        }
        SettingsPage.Note {
            visible: !!root.s.warning
            color: Theme.warning
            text: root.s.warning !== undefined ? root.s.warning : ""
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.space2
            SettingsPage.Field {
                secret: true
                label: root.s.hasKey ? "New stream key" : "Stream key"
                value: ""
                onCommitted: (v) => root.set("key", v)
            }
            GButton {
                objectName: "showKey"
                visible: !!root.s.hasKey
                text: root.shownKey !== "" ? "Hide key" : "Show key"
                onClicked: if (root.shownKey !== "") root.hideKey(); else root.shownKey = root.studio.revealStreamKey(root.Window.window)
            }
            GButton {
                visible: !!root.s.hasKey
                text: "Clear key"
                onClicked: root.set("key", "")
            }
        }
        SettingsPage.Entry {
            visible: root.shownKey !== ""
            label: "Saved key"
            TextEdit {
                objectName: "shownKey"
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
                activeFocusOnTab: true
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.WrapAnywhere
                textFormat: TextEdit.PlainText
                text: root.shownKey
                color: Theme.textPrimary
                selectionColor: Theme.accent
                selectedTextColor: Theme.accentOn
                font.pixelSize: Theme.fontControl
                Accessible.name: "Saved stream key"
            }
        }
        SettingsPage.Note {
            text: root.shownKey !== "" ? "It hides after 20 seconds or when you leave this window. Meanwhile your stream and recordings cannot capture this window."
                : root.s.hasKey ? "A key is saved with this profile, encrypted for your Windows user. It is never exported. Type another one to replace it."
                                : "Paste the key from your streaming service. It is saved encrypted for your Windows user."
        }
        GButton {
            objectName: "removeDestination"
            visible: root.several
            Layout.leftMargin: Theme.formLabel + Theme.space3
            danger: true
            text: root.confirmRemove ? "Confirm: remove '" + root.st.name + "' and its key" : "Remove destination"
            onClicked: {
                if (!root.confirmRemove) return root.confirmRemove = true
                root.forceActiveFocus()
                root.studio.removeDestination(root.selectedId)
            }
        }
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.space3
        GButton {
            objectName: "addDestination"
            enabled: root.studio !== null && root.studio.engineReady
            text: "Add destination"
            onClicked: {
                root.forceActiveFocus()
                root.studio.addDestination()
                service.forceActiveFocus(Qt.TabFocusReason)
            }
        }
        SettingsPage.Note { Layout.leftMargin: 0; text: "Stream to several places at once. Your upload carries a full stream for each." }
    }
}
