import QtQuick
import QtQuick.Layouts

// Related actions on one piece of material (DESIGN 5, button group). Its buttons are `flat`.
Item {
    default property alias buttons: row.data
    implicitWidth: row.implicitWidth + 4
    implicitHeight: Theme.controlHeight
    GFace { anchors.fill: parent; radius: height / 2; bleed: Theme.lift }
    RowLayout {
        id: row
        anchors.fill: parent
        anchors.margins: 2
        spacing: 0
    }
}
