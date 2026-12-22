pragma Singleton
import QtQuick

// Semantic tokens from DESIGN.md 3.1-3.3 (dark column). Components must use these,
// never hex literals. Only the tokens used so far exist; extend here first.
QtObject {
    readonly property color canvas: "#101116"
    readonly property color surface: "#20232B"
    readonly property color surfaceRaised: "#2C303A"
    readonly property color surfaceSelected: "#25405E"
    readonly property color textPrimary: "#F2F3F7"
    readonly property color textSecondary: "#B8BECA"
    readonly property color textTertiary: "#929BAB"
    readonly property color borderSubtle: "#363B46" // panels and separators (decorative)
    readonly property color borderControl: "#737C8F" // outline of an interactive control: 3:1 or more on canvas, surface and raised (DESIGN 7)
    readonly property color accent: "#6EA8FF"
    readonly property color accentOn: "#101827"
    readonly property color success: "#45D883"
    readonly property color danger: "#FF6A6C"
    readonly property color warning: "#FFB84D"

    readonly property int space1: 4
    readonly property int space2: 8
    readonly property int space3: 12
    readonly property int space4: 16
    readonly property int space6: 24
    readonly property int radiusSm: 6
    readonly property int radiusMd: 8
    readonly property int radiusLg: 12
    readonly property int controlHeight: 32

    readonly property int fontCaption: 12
    readonly property int fontControl: 13
    readonly property int fontBody: 14
    readonly property int fontGroupTitle: 15
    readonly property int fontPageTitle: 24
}
