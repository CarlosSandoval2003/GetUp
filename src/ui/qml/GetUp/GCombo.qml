import QtQuick
import QtQuick.Controls.Basic

// Choice list on semantic tokens. `model` is [{label, value, disabled}], `current` the saved value.
// A saved value that is not in the list (device unplugged) stays visible instead of being replaced.
ComboBox {
    id: root
    property string current: ""
    property string spokenName: "" // what the list is for; what is chosen in it follows
    signal picked(string value)

    implicitHeight: Theme.controlHeight
    hoverEnabled: true
    font.pixelSize: Theme.fontControl
    textRole: "label"
    // indexOfValue()/valueAt() do not work on a plain JS array of objects, so the lookup is explicit.
    function indexFor(v) {
        const m = model
        for (let i = 0; m && i < m.length; ++i)
            if (String(m[i].value) === v)
                return i
        return -1
    }
    function sync() { currentIndex = indexFor(current) }
    onCurrentChanged: sync()
    onModelChanged: sync()
    onCountChanged: sync() // a model that fills in later resets the index to 0; put it back on the saved value
    Component.onCompleted: sync()
    displayText: currentIndex < 0 ? current : currentText
    Accessible.name: spokenName + (displayText === "" ? "" : ": " + displayText)
    onHighlightedIndexChanged: if (popup.visible && highlightedIndex >= 0) Accessible.announce(model[highlightedIndex].label) // the focus stays on the list
    onActivated: (i) => picked(String(model[i].value))

    contentItem: Text {
        leftPadding: Theme.space2
        rightPadding: Theme.space6
        text: root.displayText
        font: root.font
        elide: Text.ElideRight
        verticalAlignment: Text.AlignVCenter
        color: root.enabled ? Theme.textPrimary : Theme.textTertiary
    }
    indicator: GIcon {
        x: root.width - width - Theme.space2
        anchors.verticalCenter: parent.verticalCenter
        name: "choose"
        color: Theme.textSecondary
    }
    background: GFace {
        bleed: root.enabled ? Theme.lift : 0
        fillA: root.hovered || root.down ? Theme.controlHover : Theme.control
        opacity: root.enabled ? 1.0 : 0.55
        rim: root.visualFocus ? Theme.accent : Theme.rim
        line: root.visualFocus ? 2 : 1
        even: root.visualFocus || Theme.highContrast ? 1 : 0
        Behavior on fillA { ColorAnimation { duration: Theme.motionHover } }
    }
    delegate: ItemDelegate {
        required property var modelData
        required property int index
        width: ListView.view ? ListView.view.width : 0
        height: Theme.controlHeight
        enabled: !modelData.disabled
        text: modelData.label
        highlighted: root.highlightedIndex === index
        contentItem: Text {
            rightPadding: mark.visible ? Theme.space6 : 0
            text: parent.text
            font.pixelSize: Theme.fontControl
            font.weight: root.currentIndex === index ? Font.DemiBold : Font.Normal
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
            color: enabled ? Theme.textPrimary : Theme.textTertiary
            GIcon { id: mark; visible: root.currentIndex === index; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; name: "check"; color: Theme.accent }
        }
        leftPadding: Theme.space2
        rightPadding: Theme.space2
        background: Rectangle { radius: Theme.radiusLg - 4; color: highlighted ? Theme.surfaceSelected : "transparent" }
    }
    popup: Popup {
        y: root.height + 4
        width: root.width
        implicitHeight: Math.min(contentItem.implicitHeight + 2 * padding, 250)
        padding: 4
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: root.popup.visible ? root.delegateModel : null
            currentIndex: root.highlightedIndex
            ScrollBar.vertical: ScrollBar { Accessible.ignored: true }
        }
        background: GGlass {}
        enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.motionPopup; easing.type: Easing.OutCubic } }
    }
}
