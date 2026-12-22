import QtQuick
import QtQuick.Controls.Basic

// Choice list on semantic tokens. `model` is [{label, value, disabled}], `current` the saved value.
// A saved value that is not in the list (device unplugged) stays visible instead of being replaced.
ComboBox {
    id: root
    property string current: ""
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
    indicator: Text {
        x: root.width - width - Theme.space2
        anchors.verticalCenter: parent.verticalCenter
        text: "\u25BE"
        color: Theme.textSecondary
        font.pixelSize: Theme.fontControl
    }
    background: Rectangle {
        radius: Theme.radiusSm
        color: root.hovered ? Theme.surfaceRaised : Theme.canvas
        opacity: root.enabled ? 1.0 : 0.6
        border.width: root.visualFocus ? 2 : 1
        border.color: root.visualFocus ? Theme.accent : Theme.borderControl
    }
    delegate: ItemDelegate {
        required property var modelData
        required property int index
        width: root.width
        height: Theme.controlHeight
        enabled: !modelData.disabled
        highlighted: root.highlightedIndex === index
        contentItem: Text {
            leftPadding: Theme.space1
            text: modelData.label
            font.pixelSize: Theme.fontControl
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
            color: enabled ? Theme.textPrimary : Theme.textTertiary
        }
        background: Rectangle { color: highlighted ? Theme.surfaceSelected : "transparent" }
    }
    popup: Popup {
        y: root.height + 2
        width: root.width
        implicitHeight: Math.min(contentItem.implicitHeight + 2, 240)
        padding: 1
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: root.popup.visible ? root.delegateModel : null
            currentIndex: root.highlightedIndex
            ScrollBar.vertical: ScrollBar {}
        }
        background: Rectangle {
            radius: Theme.radiusSm
            color: Theme.surfaceRaised
            border.width: 1
            border.color: Theme.borderSubtle
        }
    }
}
