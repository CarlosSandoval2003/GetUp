import QtQuick
import GetUp

// Divider that resizes the panel next to it: drag it, or focus it and press Left / Right. Double click or Home gives the
// standard width back.
Item {
    id: root
    property real value: 0 // width of the panel
    property real from: 0
    property real to: 0
    property real standard: from
    property int side: 1 // 1: the panel is on the left of the divider, -1: on the right
    property string label: ""
    signal moved(real value)
    function move(v) { moved(Math.round(Math.max(from, Math.min(to, v)))) }

    implicitWidth: Theme.space3
    activeFocusOnTab: true
    Accessible.role: Accessible.Splitter
    Accessible.name: label + ", " + Math.round(value) + " pixels wide"
    Accessible.description: "Left and Right arrows resize it, Home restores it"
    Keys.onLeftPressed: move(value - side * Theme.space4)
    Keys.onRightPressed: move(value + side * Theme.space4)
    Keys.onPressed: (e) => { if (e.key === Qt.Key_Home) { move(standard); e.accepted = true } }

    Rectangle {
        anchors.centerIn: parent
        readonly property bool active: root.activeFocus || mouse.pressed
        width: active || mouse.containsMouse ? 4 : 2
        height: Math.min(48, parent.height)
        radius: width / 2
        color: active ? Theme.accent : Theme.borderControl
    }
    MouseArea {
        id: mouse
        property real startX: 0
        property real startValue: 0
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.SplitHCursor
        onPressed: (e) => { startX = mapToItem(null, e.x, 0).x; startValue = root.value } // window coordinates: the divider moves with the panel
        onPositionChanged: (e) => { if (pressed) root.move(startValue + root.side * (mapToItem(null, e.x, 0).x - startX)) }
        onDoubleClicked: root.move(root.standard)
    }
}
