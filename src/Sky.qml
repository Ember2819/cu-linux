pragma Singleton
import QtQuick

// Skyhand's look: light, cloudy, balloony. Sky blues on white, deep-blue ink,
// soft blue glows instead of hard shadows, and Material 3 Expressive springs.
QtObject {
    // Surfaces: cloud bodies fade from white at the top to a pale sky blue.
    readonly property color cloudTop: "#FFFFFF"
    readonly property color cloudBottom: "#E2F0FF"
    readonly property color cloudEdge: "#CBE3FB"
    readonly property color glow: "#6FB6FF"

    // Buttons: tonal sky containers, and one saturated blue for what's active.
    readonly property color container: "#D4EAFF"
    readonly property color containerHover: "#C2E1FF"
    readonly property color containerLow: "#EAF4FF"
    readonly property color primary: "#3E8EF7"
    readonly property color primaryHover: "#2F7EEA"
    readonly property color primaryInk: "#FFFFFF"

    // Text and icons.
    readonly property color ink: "#14385E"
    readonly property color inkSoft: "#5D7FA6"
    readonly property color inkFaint: "#93AECB"
    readonly property color problem: "#C93F6A"
    readonly property color selection: "#B5D8FF"

    readonly property string font: "Google Sans Flex"

    // Icons, as 24 × 24 stroked paths.
    readonly property string iconMic: "M12 3.5a3 3 0 0 0-3 3v5a3 3 0 0 0 6 0v-5a3 3 0 0 0-3-3z M5.5 11.5a6.5 6.5 0 0 0 13 0 M12 18v2.5"
    readonly property string iconText: "M5.5 7V5.5h13V7 M12 5.5v13 M9.5 18.5h5"
    readonly property string iconSend: "M12 19V5.5 M6.5 11l5.5-5.5 5.5 5.5"
    readonly property string iconHide: "M9.5 6l6 6-6 6"
    readonly property string iconStop: "M8.5 8.5h7v7h-7z"
    readonly property string iconWorkspace: "M7 4.5h10a2.5 2.5 0 0 1 2.5 2.5v10a2.5 2.5 0 0 1-2.5 2.5H7A2.5 2.5 0 0 1 4.5 17V7A2.5 2.5 0 0 1 7 4.5z M12 9v6 M9 12h6"
    readonly property string iconSettings: "M4.5 7.5h8 M16.5 7.5h3 M14.5 5v5 M4.5 16.5h3 M11.5 16.5h8 M9.5 14v5"
    readonly property string iconCursor: "M6.5 4.5l11 6.2-4.6 1.5-2.4 4.6z M13 12.3l4 4.2"
}
