import QtQuick
import QtQuick.Layouts
import GetUp

// Always-visible mixer of the global audio inputs (right panel of DESIGN 5 lives in the Audio tab; the meters stay
// in view because a silent or clipping input must be noticed while recording).
Rectangle {
    id: root
    property var studio: null
    signal chooseDevice()
    radius: Theme.radiusLg
    color: Theme.surface
    border.width: Theme.highContrast ? 1 : 0
    border.color: Theme.borderSubtle
    implicitHeight: col.implicitHeight + Theme.space3 * 2

    ColumnLayout {
        id: col
        anchors.fill: parent
        anchors.margins: Theme.space3
        spacing: Theme.space2
        Text {
            text: "Audio mixer"
            color: Theme.textPrimary
            font.pixelSize: Theme.fontGroupTitle
            font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Text {
            visible: root.studio !== null && root.studio.audioError !== ""
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Theme.danger
            font.pixelSize: Theme.fontCaption
            text: "Audio unavailable: " + (root.studio ? root.studio.audioError : "")
            Accessible.name: text
        }
        Repeater {
            model: root.studio ? root.studio.audioKeys : []
            delegate: AudioStrip {
                required property string modelData
                Layout.fillWidth: true
                studio: root.studio
                key: modelData
                onChooseDevice: root.chooseDevice()
            }
        }
    }
}
