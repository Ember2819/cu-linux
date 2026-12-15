import QtQuick
import Skyhand

// An icon button shaped from the expressive set. It answers only inside its
// shape, squashes when pressed and springs back, and morphs to `activeShape`
// when `active`.
Item {
    id: root

    property string shape: "cookie9"
    property string activeShape: shape
    property bool active: false
    property string icon
    property real iconSize: 24
    property color fill: Sky.container
    property color fillHover: Sky.containerHover
    property color activeFill: Sky.primary
    property color ink: Sky.ink
    property color activeInk: Sky.primaryInk
    property string label

    signal clicked()

    implicitWidth: 56
    implicitHeight: 56
    opacity: enabled ? 1 : 0.45
    containmentMask: body

    Accessible.role: Accessible.Button
    Accessible.name: label
    Accessible.onPressAction: root.clicked()

    // 0 at rest, 1 when active; springs past 1 a little for the expressive bounce.
    property real morph: active ? 1 : 0
    Behavior on morph { SpringAnimation { spring: 4; damping: 0.32; epsilon: 0.002 } }

    SkyShape {
        id: body
        anchors.fill: parent
        shape: root.shape
        morphTo: root.activeShape
        progress: Math.min(1, Math.max(0, root.morph))
        color: root.active ? root.activeFill : hover.hovered ? root.fillHover : root.fill
        scale: tap.pressed ? 0.84 : hover.hovered ? 1.06 : 1
        Behavior on color { ColorAnimation { duration: 180 } }
        Behavior on scale { SpringAnimation { spring: 6; damping: 0.26; epsilon: 0.002 } }
    }

    Glyph {
        anchors.centerIn: parent
        path: root.icon
        size: root.iconSize
        color: root.active ? root.activeInk : root.ink
        scale: body.scale
        Behavior on color { ColorAnimation { duration: 180 } }
    }

    HoverHandler {
        id: hover
        cursorShape: Qt.PointingHandCursor
    }

    TapHandler {
        id: tap
        onTapped: root.clicked()
    }
}
