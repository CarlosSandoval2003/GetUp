import QtQuick
import QtQuick.Layouts
import GetUp

SettingsPage {
    id: root
    signal resetLayout()
    signal runSetup()
    readonly property var a: studio ? studio.appearance : ({})
    SettingsPage.Group {
        title: "General"
        SettingsPage.Entry {
            label: "Theme"
            GCombo {
                Layout.fillWidth: true
                Accessible.name: "Theme"
                model: [{ label: "Same as Windows", value: "system" }, { label: "Dark", value: "dark" }, { label: "Light", value: "light" }]
                current: root.a.theme || "system"
                onPicked: (v) => root.studio.setAppearance("theme", v)
            }
        }
        SettingsPage.Check {
            text: "Performance mode (no effects or motion, slower meters)"
            enabled: root.studio !== null
            checked: root.a.performance === true
            onToggled: root.studio.setAppearance("performance", checked)
        }
        SettingsPage.Entry {
            label: "First steps"
            GButton {
                objectName: "runSetup"
                text: "Run the setup again"
                Accessible.description: "Asks again for the screen, the camera, the microphone and the quality"
                onClicked: root.runSetup()
            }
            Item { Layout.fillWidth: true }
        }
    }
    SettingsPage.Group {
        title: "Window"
        SettingsPage.Entry {
            label: "Main window"
            GButton {
                objectName: "resetLayout"
                text: "Reset window layout"
                Accessible.description: "Gives the window and its panels their standard size"
                onClicked: root.resetLayout()
            }
            Item { Layout.fillWidth: true }
        }
    }
}
