import QtQuick
import Skyhand

// An icon button shaped from the expressive set. It answers only inside its
// shape, takes a flat tint when hovered, shrinks under the finger and springs
// back, and morphs to `activeShape` when `active`.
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
    opacity: enabled ? 1 : Sky.disabledOpacity
    containmentMask: body

    Accessible.role: Accessible.Button
    Accessible.name: label
    Accessible.onPressAction: root.clicked()

    // 0 at rest, 1 when active; springs past 1 a little for the expressive bounce.
    property real morph: active ? 1 : 0
    Behavior on morph { DitherSpring { kind: "springy" } }

    SkyShape {
        id: body
        anchors.fill: parent
        shape: root.shape
        morphTo: root.activeShape
        progress: Math.min(1, Math.max(0, root.morph))
        color: root.active ? root.activeFill : hover.hovered ? root.fillHover : root.fill
        scale: tap.pressed ? Dither.pressScale.iconButton : 1
        Behavior on color { ColorAnimation { duration: 160 } }
        Behavior on scale { DitherSpring { kind: "press" } }
    }

    Glyph {
        anchors.centerIn: parent
        path: root.icon
        size: root.iconSize
        color: root.active ? root.activeInk : root.ink
        scale: body.scale
        Behavior on color { ColorAnimation { duration: 160 } }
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
