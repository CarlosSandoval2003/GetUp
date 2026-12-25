pragma Singleton
import QtQuick

// Semantic tokens from DESIGN.md 3 and 4. Components use these, never hex literals.
// Main.qml writes the preference flags; everything else is read-only.
QtObject {
    property bool dark: true
    property bool highContrast: false
    property bool reducedMotion: false
    property bool reducedTransparency: false
    property bool performance: false
    property Item backdrop: null // what a glass surface samples: the app content, never the overlay

    // scripts/verify-theme.py parses this block and checks the contrast of every column.
    readonly property var palettes: ({
        dark: {
            canvas: "#101116", surface: "#20232B", surfaceRaised: "#2C303A", surfaceSelected: "#25405E",
            textPrimary: "#F2F3F7", textSecondary: "#B8BECA", textTertiary: "#929BAB",
            borderSubtle: "#363B46", borderControl: "#737C8F", accent: "#6EA8FF", accentOn: "#101827",
            success: "#45D883", warning: "#FFB84D", danger: "#FF6A6C", info: "#66CFFF", neutral: "#A0A9B7"
        },
        light: {
            canvas: "#F4F4F7", surface: "#FFFFFF", surfaceRaised: "#EAECF0", surfaceSelected: "#E3EDFF",
            textPrimary: "#18202D", textSecondary: "#515B6C", textTertiary: "#5C6676",
            borderSubtle: "#DCE0E6", borderControl: "#737C8F", accent: "#2864D8", accentOn: "#FFFFFF",
            success: "#126438", warning: "#7D5000", danger: "#B52732", info: "#145C81", neutral: "#586274"
        },
        hcDark: {
            canvas: "#000000", surface: "#000000", surfaceRaised: "#14161C", surfaceSelected: "#0E2F57",
            textPrimary: "#FFFFFF", textSecondary: "#FFFFFF", textTertiary: "#C9CED8",
            borderSubtle: "#8B93A3", borderControl: "#FFFFFF", accent: "#9CC5FF", accentOn: "#000000",
            success: "#6BF0A4", warning: "#FFCF7A", danger: "#FF9A9B", info: "#9BE0FF", neutral: "#D0D6E0"
        },
        hcLight: {
            canvas: "#FFFFFF", surface: "#FFFFFF", surfaceRaised: "#F0F1F4", surfaceSelected: "#CFE0FF",
            textPrimary: "#000000", textSecondary: "#000000", textTertiary: "#333B47",
            borderSubtle: "#5C6676", borderControl: "#000000", accent: "#0A3F9C", accentOn: "#FFFFFF",
            success: "#0B4D2A", warning: "#5C3A00", danger: "#8E0F1A", info: "#0B4260", neutral: "#2F3745"
        }
    })
    readonly property var p: palettes[highContrast ? (dark ? "hcDark" : "hcLight") : (dark ? "dark" : "light")]

    readonly property color canvas: p.canvas
    readonly property color surface: p.surface
    readonly property color surfaceRaised: p.surfaceRaised
    readonly property color surfaceSelected: p.surfaceSelected
    readonly property color textPrimary: p.textPrimary
    readonly property color textSecondary: p.textSecondary
    readonly property color textTertiary: p.textTertiary
    readonly property color borderSubtle: p.borderSubtle // panels and separators (decorative)
    readonly property color borderControl: p.borderControl // outline of an interactive control: 3:1 or more (DESIGN 7)
    readonly property color accent: p.accent
    readonly property color accentOn: p.accentOn
    readonly property color success: p.success
    readonly property color warning: p.warning
    readonly property color danger: p.danger
    readonly property color info: p.info
    readonly property color neutral: p.neutral

    readonly property int space1: 4
    readonly property int space2: 8
    readonly property int space3: 12
    readonly property int space4: 16
    readonly property int space6: 24
    readonly property int space8: 32
    readonly property int space12: 48
    readonly property int radiusSm: 6
    readonly property int radiusMd: 8
    readonly property int radiusLg: 12
    readonly property int radiusXl: 16
    readonly property int controlHeight: 32
    readonly property int formLabel: 168 // label column of Settings

    // Family is set once on the application (main.cpp).
    readonly property int fontCaption: 12
    readonly property int fontControl: 13
    readonly property int fontBody: 14
    readonly property int fontGroupTitle: 15
    readonly property int fontSectionTitle: 18
    readonly property int fontPageTitle: 24
    readonly property int fontDisplay: 30 // the welcome page only

    // Motion (DESIGN 4): zero when the user or the performance profile asks for none.
    readonly property bool still: reducedMotion || performance
    readonly property int motionHover: still ? 0 : 100
    readonly property int motionPress: still ? 0 : 120
    readonly property int motionPopup: still ? 0 : 200

    // Material (DESIGN 2.3, "Regular"). Opaque fallback for accessibility and performance.
    readonly property bool opaqueMaterials: reducedTransparency || highContrast || performance
    readonly property int glassBlur: 20
    readonly property real glassTint: dark ? 0.65 : 0.72
    readonly property real glassHighlight: dark ? 0.16 : 0.10
}
