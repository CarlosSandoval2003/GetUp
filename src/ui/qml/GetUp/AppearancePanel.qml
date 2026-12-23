import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

// Appearance preferences (DESIGN 2.4). A Windows accessibility setting that is on wins: the box shows as
// checked and cannot be unchecked here.
ColumnLayout {
    id: root
    property var studio: null
    signal resetLayout()
    readonly property var a: studio ? studio.appearance : ({})
    spacing: Theme.space2

    Text {
        text: "Theme"
        color: Theme.textSecondary
        font.pixelSize: Theme.fontCaption
    }
    GCombo {
        Layout.fillWidth: true
        Accessible.name: "Theme"
        model: [{ label: "Same as Windows", value: "system" }, { label: "Dark", value: "dark" }, { label: "Light", value: "light" }]
        current: root.a.theme || "system"
        onPicked: (v) => root.studio.setAppearance("theme", v)
    }
    Repeater {
        model: [
            { key: "highContrast", system: "systemHighContrast", label: "High contrast" },
            { key: "reducedMotion", system: "systemReducedMotion", label: "Reduce motion" },
            { key: "reducedTransparency", system: "systemReducedTransparency", label: "Reduce transparency" },
            { key: "performance", system: "", label: "Performance mode (no effects or motion)" }
        ]
        delegate: GCheck {
            required property var modelData
            readonly property bool forced: root.a[modelData.system] === true
            Layout.fillWidth: true
            text: modelData.label
            enabled: root.studio !== null && !forced
            checked: forced || root.a[modelData.key] === true
            Accessible.description: forced ? "Turned on in Windows settings" : ""
            onToggled: root.studio.setAppearance(modelData.key, checked)
        }
    }
    GButton {
        objectName: "resetLayout"
        Layout.fillWidth: true
        text: "Reset window layout"
        Accessible.description: "Gives the window and its panels their standard size"
        onClicked: root.resetLayout()
    }
    Item { Layout.fillHeight: true }
}
