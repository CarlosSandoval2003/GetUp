import QtQuick
import QtQuick.Window

Window {
    width: 1280
    height: 720
    minimumWidth: 640
    minimumHeight: 360
    visible: true
    title: "GetUp"
    color: Theme.canvas

    // Truthful placeholder: no engine is connected in P00. No fake status or controls.
    Column {
        anchors.centerIn: parent
        spacing: Theme.space4

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "GetUp"
            color: Theme.textPrimary
            font.pixelSize: Theme.fontPageTitle
            font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Engine not connected (development shell)"
            color: Theme.textSecondary
            font.pixelSize: Theme.fontBody
            Accessible.name: text
        }
    }
}
