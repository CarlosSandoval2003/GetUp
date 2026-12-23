import QtQuick
import QtQuick.Layouts
import GetUp

// Where the stream goes. Changes apply to the next stream. The stream key is write-only: the page only knows whether one is set.
// It is stored encrypted for this Windows user (outside the profile file).
SettingsPage {
    id: root
    readonly property var s: studio ? studio.streamSettings : ({})
    readonly property var st: studio ? studio.streaming : ({ state: "idle", error: "" })
    function set(key, v) { studio.setStreamSetting(key, v) }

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
                visible: !!root.s.hasKey
                text: "Clear key"
                onClicked: root.set("key", "")
            }
        }
        SettingsPage.Note {
            text: root.s.hasKey ? "A key is saved with this profile, encrypted for your Windows user. It is never shown or exported. Type another one to replace it."
                                : "Paste the key from your streaming service. It is saved encrypted for your Windows user."
        }
        SettingsPage.Note {
            visible: root.streamLock === "" && !!root.st.error
            color: Theme.danger
            text: "Last stream ended with an error: " + root.st.error
        }
    }
}
