import QtQuick
import GetUp

// A Windows accessibility setting that is on wins: the box shows as checked and cannot be unchecked here (DESIGN 2.4).
SettingsPage {
    id: root
    readonly property var a: studio ? studio.appearance : ({})
    SettingsPage.Group {
        title: "Display"
        Repeater {
            model: [
                { key: "highContrast", system: "systemHighContrast", label: "High contrast" },
                { key: "reducedMotion", system: "systemReducedMotion", label: "Reduce motion" },
                { key: "reducedTransparency", system: "systemReducedTransparency", label: "Reduce transparency" }
            ]
            delegate: SettingsPage.Check {
                required property var modelData
                readonly property bool forced: root.a[modelData.system] === true
                text: modelData.label + (forced ? " (turned on in Windows settings)" : "")
                enabled: root.studio !== null && !forced
                checked: forced || root.a[modelData.key] === true
                onToggled: root.studio.setAppearance(modelData.key, checked)
            }
        }
    }
}
