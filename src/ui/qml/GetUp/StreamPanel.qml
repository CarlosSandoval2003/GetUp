import QtQuick
import QtQuick.Layouts
import GetUp

// Where the stream goes. Changes apply to the next stream. The page only knows whether a stream key is saved (encrypted for this
// Windows user, outside the profile file); it gets the key itself only while the user asks to see it.
SettingsPage {
    id: root
    readonly property var s: studio ? studio.streamSettings : ({})
    readonly property var st: studio ? studio.streaming : ({ state: "idle", error: "" })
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
        visible: root.st.outcome === "failed"
        Layout.leftMargin: 0
        color: Theme.danger
        font.pixelSize: Theme.fontControl
        text: "The last stream failed. " + root.st.error
    }
    SettingsPage.Group {
        title: "Destination"
        lock: root.streamLock
        SettingsPage.Entry {
            label: "Service"
            GCombo {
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
    }
}
