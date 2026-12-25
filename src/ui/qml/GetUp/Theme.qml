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
    property real textScale: 1 // 1 to 1.5: text and the controls that hold it; icons and pictures keep their size
    property string density: "normal" // compact | normal | roomy
    property string style: "solid" // solid | glass
    property string glassLevel: "normal" // clear | normal | tinted
    property Item backdrop: null // what a glass surface samples: the app content, never the overlay

    // scripts/verify-theme.py parses this block and checks the contrast of every column.
    readonly property var palettes: ({
        dark: {
            canvas: "#101116", surface: "#20232B", surfaceRaised: "#2C303A", surfaceSelected: "#25405E",
            textPrimary: "#F2F3F7", textSecondary: "#B8BECA", textTertiary: "#929BAB",
            borderSubtle: "#363B46", borderControl: "#737C8F", accent: "#6EA8FF", accentOn: "#101827",
            control: "#363C49", controlHover: "#434A5A", track: "#14161C", thumb: "#3B4866", switchOff: "#737C8F", mainA: "#2C68E0", mainB: "#7650E6", mainOn: "#FFFFFF",
            success: "#45D883", warning: "#FFB84D", danger: "#FF6A6C", dangerBody: "#FF4650", dangerOn: "#FFB3B4", info: "#66CFFF", neutral: "#A0A9B7"
        },
        light: {
            canvas: "#F4F4F7", surface: "#FFFFFF", surfaceRaised: "#EAECF0", surfaceSelected: "#E3EDFF",
            textPrimary: "#18202D", textSecondary: "#515B6C", textTertiary: "#5C6676",
            borderSubtle: "#DCE0E6", borderControl: "#737C8F", accent: "#2864D8", accentOn: "#FFFFFF",
            control: "#E7EAF1", controlHover: "#DBE0EA", track: "#E7EAF1", thumb: "#FFFFFF", switchOff: "#737C8F", mainA: "#1F5FD6", mainB: "#6C46D2", mainOn: "#FFFFFF",
            success: "#126438", warning: "#7D5000", danger: "#B52732", dangerBody: "#E0313D", dangerOn: "#7E1520", info: "#145C81", neutral: "#586274"
        },
        hcDark: {
            canvas: "#000000", surface: "#000000", surfaceRaised: "#14161C", surfaceSelected: "#0E2F57",
            textPrimary: "#FFFFFF", textSecondary: "#FFFFFF", textTertiary: "#C9CED8",
            borderSubtle: "#8B93A3", borderControl: "#FFFFFF", accent: "#9CC5FF", accentOn: "#000000",
            control: "#000000", controlHover: "#14161C", track: "#000000", thumb: "#0E2F57", switchOff: "#C9CED8", mainA: "#9CC5FF", mainB: "#9CC5FF", mainOn: "#000000",
            success: "#6BF0A4", warning: "#FFCF7A", danger: "#FF9A9B", dangerBody: "#FF9A9B", dangerOn: "#FFD0D0", info: "#9BE0FF", neutral: "#D0D6E0"
        },
        hcLight: {
            canvas: "#FFFFFF", surface: "#FFFFFF", surfaceRaised: "#F0F1F4", surfaceSelected: "#CFE0FF",
            textPrimary: "#000000", textSecondary: "#000000", textTertiary: "#333B47",
            borderSubtle: "#5C6676", borderControl: "#000000", accent: "#0A3F9C", accentOn: "#FFFFFF",
            control: "#FFFFFF", controlHover: "#F0F1F4", track: "#FFFFFF", thumb: "#CFE0FF", switchOff: "#333B47", mainA: "#0A3F9C", mainB: "#0A3F9C", mainOn: "#FFFFFF",
            success: "#0B4D2A", warning: "#5C3A00", danger: "#8E0F1A", dangerBody: "#8E0F1A", dangerOn: "#6E0A13", info: "#0B4260", neutral: "#2F3745"
        }
    })
    // The Glass style: the same names, see-through where they are surfaces, over the light of the window (GSheet.qml). #AARRGGBB.
    // The script checks them too, over the lightest and the darkest place of that light.
    readonly property var glassPalettes: ({
        dark: {
            base: "#080B16", lightA: "#1A3A96", lightB: "#472A92", lightC: "#0A4562", orbit: "#8CB9D2FF", shadow: "#66000000", titleBar: "#232A78", bars: "#111D4A",
            tint: "#0E1326", tintRaised: "#18203A",
            canvas: "#73050813", surface: "#178FAEFF", surfaceRaised: "#198FAEFF", surfaceSelected: "#803A6CE0",
            textPrimary: "#F6F8FF", textSecondary: "#D0D7E8", textTertiary: "#C4CDE0",
            borderSubtle: "#29FFFFFF", borderControl: "#94FFFFFF", accent: "#AECDFF", accentOn: "#0A1226",
            control: "#2E9DB8FF", controlHover: "#479DB8FF", track: "#73050813", thumb: "#803A6CE0", switchOff: "#7C86A6", mainA: "#2C68E0", mainB: "#7650E6", mainOn: "#FFFFFF",
            success: "#6BE8A2", warning: "#FFC976", danger: "#FFB9BB", dangerBody: "#FF3D4C", dangerOn: "#FFE1E2", info: "#9ADFFF", neutral: "#C8CFDC"
        },
        light: {
            base: "#E9EEFA", lightA: "#B3CDFF", lightB: "#D8C8FF", lightC: "#BDE8F7", orbit: "#D9FFFFFF", shadow: "#40395080", titleBar: "#C9D2FD", bars: "#D9E3FE",
            tint: "#FAFBFF", tintRaised: "#FFFFFF",
            canvas: "#59FFFFFF", surface: "#99FFFFFF", surfaceRaised: "#C7FFFFFF", surfaceSelected: "#40286AE8",
            textPrimary: "#121A2A", textSecondary: "#3F4A5E", textTertiary: "#4A5568",
            borderSubtle: "#26203A70", borderControl: "#B3223358", accent: "#1B4BB2", accentOn: "#FFFFFF",
            control: "#99FFFFFF", controlHover: "#D9FFFFFF", track: "#1F203A70", thumb: "#E6FFFFFF", switchOff: "#66708C", mainA: "#1F5FD6", mainB: "#6C46D2", mainOn: "#FFFFFF",
            success: "#0E5630", warning: "#6B4400", danger: "#A3202B", dangerBody: "#E0313D", dangerOn: "#5E0C14", info: "#0F4E6E", neutral: "#4A5568"
        }
    })
    readonly property bool glassy: style === "glass" && !opaqueMaterials
    readonly property var glass: glassPalettes[dark ? "dark" : "light"]
    readonly property var solid: palettes[highContrast ? (dark ? "hcDark" : "hcLight") : (dark ? "dark" : "light")] // for what nothing may show through
    readonly property var p: glassy ? glass : solid

    readonly property color titleBar: glassy ? glass.titleBar : solid.canvas // Windows and libobs paint these two, each in one colour
    readonly property color previewBars: glassy ? glass.bars : "#202020"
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
    readonly property color control: p.control // the body of a button
    readonly property color controlHover: p.controlHover
    readonly property color track: p.track // of a segmented control, and its thumb
    readonly property color thumb: p.thumb
    readonly property color switchOff: p.switchOff
    readonly property color mainA: p.mainA // the main action, in the colours of the logo; a switch that is on has the first
    readonly property color mainB: p.mainB
    readonly property color mainOn: p.mainOn
    readonly property color success: p.success
    readonly property color warning: p.warning
    readonly property color danger: p.danger
    readonly property color dangerOn: p.dangerOn // the label of a button that stops or removes something
    readonly property var dangerFills: [0.24, 0.34] // how much red it has, and with the pointer on it
    readonly property color dangerFill: Qt.alpha(p.dangerBody, highContrast ? 0 : dangerFills[0])
    readonly property color dangerHover: Qt.alpha(p.dangerBody, dangerFills[1])
    readonly property color info: p.info
    readonly property color neutral: p.neutral

    readonly property real gap: density === "compact" ? 0.75 : 1
    readonly property int space1: 4 * gap
    readonly property int space2: 8 * gap
    readonly property int space3: 12 * gap
    readonly property int space4: 16 * gap
    readonly property int space6: 24 * gap
    readonly property int space8: 32 * gap
    readonly property int space12: 48 * gap
    readonly property int radiusSm: 6
    readonly property int radiusMd: 10
    readonly property int radiusLg: 12
    readonly property int radiusXl: 16
    readonly property int controlHeight: (density === "compact" ? 28 : density === "roomy" ? 38 : 32) + 16 * (textScale - 1)
    readonly property int stripHeight: 24 * textScale // buttons of the mixer strips, the same in every density: the mixer must fit
    readonly property int formLabel: 168 * textScale // label column of Settings

    // Family is set once on the application (main.cpp).
    readonly property int fontCaption: Math.round(12 * textScale)
    readonly property int fontControl: Math.round(13 * textScale)
    readonly property int fontBody: Math.round(14 * textScale)
    readonly property int fontGroupTitle: Math.round(15 * textScale)
    readonly property int fontSectionTitle: Math.round(18 * textScale)
    readonly property int fontPageTitle: Math.round(24 * textScale)
    readonly property int fontDisplay: Math.round(30 * textScale) // the welcome page only

    // Motion (DESIGN 4): zero when the user or the performance profile asks for none.
    readonly property bool still: reducedMotion || performance
    readonly property int motionHover: still ? 0 : 100
    readonly property int motionPress: still ? 0 : 120
    readonly property int motionPopup: still ? 0 : 200
    readonly property int motionMove: still ? 0 : 190 // the thumb of a switch or of a segmented control

    // Material (DESIGN 2.3, "Regular"). Opaque fallback for accessibility and performance.
    readonly property bool opaqueMaterials: reducedTransparency || highContrast || performance
    readonly property int glassBlur: 32 // with less, the letters behind can still be read
    // How much of the menu's own colour covers what is behind it: dark, light. scripts/verify-theme.py checks its text over the accent.
    readonly property var glassTints: ({ clear: [0.55, 0.60], normal: [0.65, 0.72], tinted: [0.85, 0.88] })
    readonly property real glassTint: glassTints[glassLevel][dark ? 0 : 1]
    readonly property real glassHighlight: dark ? 0.16 : 0.10
    // The same in the Glass style, where it covers the light of the window: dark, light.
    readonly property var sheetCovers: ({ clear: [0.44, 0.30], normal: [0.52, 0.50], tinted: [0.78, 0.78] })
    readonly property real sheetCover: sheetCovers[glassLevel][dark ? 0 : 1]
    readonly property real menuCover: (1 + sheetCover) / 2

    // The light on a control, and its shadow. High contrast has an outline in their place.
    readonly property real sheen: highContrast ? 0 : glassy ? (dark ? 0.12 : 0.70) : dark ? 0.05 : 0
    readonly property color rim: highContrast ? borderControl : dark ? (glassy ? "#70FFFFFF" : "#38FFFFFF") : glassy ? "#FFFFFFFF" : "#00FFFFFF"
    readonly property color mainRim: highContrast ? borderControl : "#8CFFFFFF"
    readonly property var mainSheens: [0.08, 0.12] // the same on the main action, and with the pointer on it
    readonly property color selectedRim: Qt.alpha(accent, dark || highContrast ? 1 : 0.65)
    readonly property color knob: highContrast ? textPrimary : "#FFFFFF" // of a slider
    readonly property int lift: opaqueMaterials ? 0 : 3
    readonly property int glow: opaqueMaterials ? 0 : 10
    readonly property color controlShadow: dark ? "#40000000" : "#33304878"
    readonly property color mainShadow: Qt.alpha(mainB, dark ? 0.55 : 0.40)
}
