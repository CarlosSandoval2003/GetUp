import QtQuick
import QtQuick.Layouts
import QtQuick.Window
import GetUp

// A question with its reasons and one button for each answer. A window of its own, because the native preview paints over anything
// drawn inside the main one. Escape closes it, which must always be the harmless answer.
Window {
    id: root
    property string heading: ""
    property var reasons: []
    property string noReason: "" // what it says without any
    default property alias choices: row.data

    component Choice: GButton {
        width: Math.min(implicitWidth, parent.width)
        pill: true
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
    }
    function open(first) { // with the focus on that button
        show()
        raise()
        requestActivate()
        first.forceActiveFocus(Qt.TabFocusReason)
    }

    flags: Qt.Dialog | Qt.MSWindowsFixedSizeDialogHint
    modality: Qt.ApplicationModal
    color: Theme.solid.surface
    width: 460 * Theme.textScale
    height: body.implicitHeight + Theme.space6 * 2

    Shortcut { sequence: "Escape"; onActivated: root.close() }
    GSheet { anchors.fill: parent; radius: 0 }
    ColumnLayout {
        id: body
        x: Theme.space6
        y: Theme.space6
        width: parent.width - Theme.space6 * 2
        spacing: Theme.space3
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: root.heading
            color: Theme.textPrimary
            font.pixelSize: Theme.fontSectionTitle
            font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Repeater {
            model: root.reasons.length > 0 || root.noReason === "" ? root.reasons : [root.noReason]
            delegate: Text {
                required property string modelData
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                color: Theme.textPrimary
                font.pixelSize: Theme.fontBody
                text: modelData
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
        }
        Flow {
            id: row
            Layout.fillWidth: true
            Layout.topMargin: Theme.space2
            spacing: Theme.space2
        }
    }
}
