import QtQuick

// A text that appears because something happened. A screen reader says it at once, wherever its focus is.
Text {
    id: root
    function say() { if (visible && text !== "") Accessible.announce(text, Accessible.Assertive) }
    wrapMode: Text.WordWrap
    font.pixelSize: Theme.fontCaption
    onTextChanged: Qt.callLater(say)
    onVisibleChanged: Qt.callLater(say)
    Accessible.role: Accessible.AlertMessage
    Accessible.name: text
}
