pragma Singleton
import QtQuick

// Semantic tokens from DESIGN.md 3.1 (dark column). Components must use these,
// never hex literals. Only the tokens used so far exist; extend here first.
QtObject {
    readonly property color canvas: "#101116"
    readonly property color textPrimary: "#F2F3F7"
    readonly property color textSecondary: "#B8BECA"
    readonly property int space4: 16
    readonly property int fontBody: 14
    readonly property int fontPageTitle: 24
}
