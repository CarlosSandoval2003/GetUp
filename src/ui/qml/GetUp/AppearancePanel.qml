import QtQuick
import QtQuick.Layouts
import GetUp

SettingsPage {
    id: root
    signal resetLayout()
    signal runSetup()
    readonly property var a: studio ? studio.appearance : ({})
    readonly property int wantedText: Number(a.textScale) || a.systemTextScale || 100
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
        SettingsPage.Entry {
            label: "Style"
            also: "glass liquid transparent translucent look"
            enabled: !Theme.opaqueMaterials
            GCombo {
                objectName: "style"
                Layout.fillWidth: true
                Accessible.name: "Style"
                model: [{ label: "Standard", value: "solid" }, { label: "Glass", value: "glass" }]
                current: root.a.style || "solid"
                onPicked: (v) => root.studio.setAppearance("style", v)
            }
        }
        SettingsPage.Entry {
            label: "Text size"
            also: "font letters bigger larger zoom scale"
            GCombo {
                objectName: "textScale"
                Layout.fillWidth: true
                Accessible.name: "Text size"
                model: [{ label: "Same as Windows (" + (root.a.systemTextScale || 100) + " %)", value: "0" }].concat(["100", "110", "125", "150"].map(v => ({ label: v + " %", value: v })))
                current: root.a.textScale || "0"
                onPicked: (v) => root.studio.setAppearance("textScale", v)
            }
        }
        SettingsPage.Note {
            objectName: "textRoom"
            visible: Math.round(Theme.textScale * 100) < root.wantedText
            text: "Shown at " + Math.round(Theme.textScale * 100) + " %, the most that fits this screen."
        }
        SettingsPage.Entry {
            label: "Spacing"
            also: "density compact size of the buttons"
            GCombo {
                objectName: "density"
                Layout.fillWidth: true
                Accessible.name: "Spacing"
                model: [{ label: "Compact", value: "compact" }, { label: "Standard", value: "normal" }, { label: "Roomy, with taller buttons", value: "roomy" }]
                current: root.a.density || "normal"
                onPicked: (v) => root.studio.setAppearance("density", v)
            }
        }
        SettingsPage.Note {
            visible: root.a.density === "roomy" && Theme.density !== "roomy"
            text: "This screen is too short for taller buttons."
        }
        SettingsPage.Entry {
            label: "Transparency"
            also: "glass blur translucent menus tint"
            enabled: !Theme.opaqueMaterials
            GCombo {
                objectName: "glass"
                Layout.fillWidth: true
                Accessible.name: "Transparency"
                model: [{ label: "Clearer", value: "clear" }, { label: "Standard", value: "normal" }, { label: "More solid", value: "tinted" }]
                current: root.a.glass || "normal"
                onPicked: (v) => root.studio.setAppearance("glass", v)
            }
        }
        SettingsPage.Note {
            text: Theme.opaqueMaterials ? "Glass is off: performance mode, high contrast or reduced transparency makes everything solid."
                : Theme.glassy ? "How much light shows through the panels and the menus." : "How much shows through the menus of the main window."
        }
        SettingsPage.Check {
            text: "Performance mode (no effects or motion, slower meters)"
            enabled: root.studio !== null
            checked: root.a.performance === true
            onToggled: root.studio.setAppearance("performance", checked)
        }
        SettingsPage.Entry {
            label: "Standard look"
            GButton {
                objectName: "resetAppearance"
                text: "Reset appearance"
                Accessible.description: "Puts the theme, the style, the text size, the spacing, the transparency and performance mode back"
                onClicked: {
                    const standard = { theme: "system", style: "solid", textScale: "0", density: "normal", glass: "normal", performance: false }
                    for (const key in standard) root.studio.setAppearance(key, standard[key])
                }
            }
            Item { Layout.fillWidth: true }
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
