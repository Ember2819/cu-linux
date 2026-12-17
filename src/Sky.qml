pragma Singleton
import QtQuick
import Skyhand

// Skyhand's look, in Dither's terms (see dither.h): flat surfaces with a 1px
// hairline instead of glows and gradients, one desaturated accent, Geist for
// words, named springs for motion, and Bayer dithering wherever something
// would fade. The colours follow the palette and mode picked in settings,
// light or dark.
QtObject {
    readonly property var c: Dither.colors
    readonly property real stateTint: Dither.state.pressed

    // Surfaces: the pill and the drawers float over any window, so they're
    // Dither's background with a hairline that's always seen.
    readonly property color body: c.bg
    readonly property color edge: c.hairlineStrong

    // Buttons: raised tonal containers, and the one accent for what's active.
    // Hovered, a control takes a flat tint of its content colour.
    readonly property color container: c.raised
    readonly property color containerHover: Dither.tint(c.raised, c.text, stateTint)
    readonly property color containerLow: c.surface
    readonly property color containerLowHover: Dither.tint(c.surface, c.text, stateTint)
    readonly property color primary: c.accent
    readonly property color primaryHover: Dither.tint(c.accent, c.onAccent, stateTint * 1.5)
    readonly property color primaryInk: c.onAccent

    // Text and icons.
    readonly property color ink: c.text
    readonly property color inkSoft: c.textSecondary
    readonly property color inkFaint: c.textTertiary
    readonly property color problem: c.danger
    readonly property color selection: c.accentWash
    readonly property real disabledOpacity: Dither.state.disabledContent

    // The type scale.
    readonly property font titleFont: Dither.font("title")
    readonly property font promptFont: Qt.font({ family: titleFont.family, pixelSize: titleFont.pixelSize, weight: Font.Normal })
    readonly property font bodyFont: Dither.font("body")
    readonly property font smallFont: Dither.font("small")
    readonly property font buttonFont: Dither.font("button")
    readonly property font overlineFont: Dither.font("overline")

    // The agent's cursor keeps its own colours whatever the theme: a white
    // pointer with a blue glow reads on any window it points at.
    readonly property color cursorBody: "#FFFFFF"
    readonly property color cursorGlow: "#6FB6FF"
    readonly property color cursorTag: "#3E8EF7"
    readonly property color cursorTagEnd: "#2F7EEA"
    readonly property color cursorTagInk: "#FFFFFF"
    readonly property string cursorFont: "Geist"

    // Icons, as 24 × 24 stroked paths.
    readonly property string iconMic: "M12 3.5a3 3 0 0 0-3 3v5a3 3 0 0 0 6 0v-5a3 3 0 0 0-3-3z M5.5 11.5a6.5 6.5 0 0 0 13 0 M12 18v2.5"
    readonly property string iconText: "M5.5 7V5.5h13V7 M12 5.5v13 M9.5 18.5h5"
    readonly property string iconSend: "M12 19V5.5 M6.5 11l5.5-5.5 5.5 5.5"
    readonly property string iconHide: "M9.5 6l6 6-6 6"
    readonly property string iconPause: "M9 6v12 M15 6v12"
    readonly property string iconPlay: "M8 5l10 7-10 7z"
    readonly property string iconClose: "M6 6l12 12 M6 18L18 6"
    readonly property string iconStop: "M8.5 8.5h7v7h-7z"
    readonly property string iconWorkspace: "M7 4.5h10a2.5 2.5 0 0 1 2.5 2.5v10a2.5 2.5 0 0 1-2.5 2.5H7A2.5 2.5 0 0 1 4.5 17V7A2.5 2.5 0 0 1 7 4.5z M12 9v6 M9 12h6"
    readonly property string iconSettings: "M4.5 7.5h8 M16.5 7.5h3 M14.5 5v5 M4.5 16.5h3 M11.5 16.5h8 M9.5 14v5"
    readonly property string iconCursor: "M6.5 4.5l11 6.2-4.6 1.5-2.4 4.6z M13 12.3l4 4.2"
    readonly property string iconCheck: "M6 12.5l4 4 8-9"
}
