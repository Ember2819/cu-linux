import QtQuick
import QtQuick.Effects
import QtQuick.Shapes
import Skyhand

// The agent's cursor: a puffy white pointer with a soft blue glow and a name tag,
// on a click-through layer over the whole screen. It springs after wherever the
// agent sends it, leans into its turns, and ripples when it clicks.
Window {
    id: win

    width: Screen.width
    height: Screen.height
    visible: false
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowTransparentForInput | Qt.WindowDoesNotAcceptFocus
    title: "Skyhand cursor"

    onWidthChanged: agentCursor.area = Qt.size(width, height)
    onHeightChanged: agentCursor.area = Qt.size(width, height)
    Component.onCompleted: agentCursor.area = Qt.size(width, height)

    // 1 on screen, 0 gone; the arrow pops in like a balloon and shrinks away.
    property real presence: agentCursor.active ? 1 : 0
    Behavior on presence { SpringAnimation { spring: 4; damping: 0.3; epsilon: 0.004 } }
    onPresenceChanged: hideWhenGone()
    // Once it has shrunk away, the overlay unmaps. A cursor that goes away
    // before it ever popped in has no shrinking to wait for.
    function hideWhenGone() {
        if (!agentCursor.active && !agentCursor.label && presence <= 0.02)
            win.visible = false
    }

    Connections {
        target: agentCursor
        function onActiveChanged() {
            if (agentCursor.active) {
                // Appears where it was sent, rather than flying in from the
                // last place it was: the springs are off until the position
                // that comes right after this has landed. px and py stay
                // bound to the cursor, so nothing is assigned here.
                pointer.springs = false
                Qt.callLater(() => pointer.springs = true)
                win.visible = true
            } else {
                win.hideWhenGone()
            }
        }
        function onHighlightChanged() {
            if (agentCursor.label)
                win.visible = true
            else
                win.hideWhenGone()
        }
        function onClicked(at) {
            ripple.restart()
            squash.restart()
        }
    }

    Rectangle {
        anchors.fill: parent
        visible: lookMode
        gradient: Gradient {
            GradientStop { position: 0; color: "#253247" }
            GradientStop { position: 1; color: "#141b27" }
        }
    }

    // The marker has its own lifetime and never moves the real pointer.
    Item {
        id: marker
        objectName: "highlight"
        visible: agentCursor.label.length > 0
        x: agentCursor.marker.x
        y: agentCursor.marker.y
        z: 2
        Rectangle {
            width: 38; height: width; radius: width / 2
            x: -width / 2; y: x
            color: "transparent"
            border.width: 3
            border.color: Sky.cursorTag
            Rectangle {
                anchors.fill: parent
                anchors.margins: -1
                radius: width / 2
                color: "transparent"
                border.color: Sky.cursorBody
            }
            SequentialAnimation on scale {
                running: marker.visible
                loops: Animation.Infinite
                NumberAnimation { from: 0.94; to: 1.1; duration: 850; easing.type: Easing.InOutSine }
                NumberAnimation { from: 1.1; to: 0.94; duration: 850; easing.type: Easing.InOutSine }
            }
        }
        Rectangle {
            width: Math.min(250, caption.implicitWidth + 28)
            height: caption.height + 16
            radius: 14
            x: Math.max(8 - marker.x, Math.min(-width / 2, win.width - marker.x - width - 8))
            y: marker.y > height + 38 ? -height - 28 : 28
            color: Sky.cursorTagEnd
            border.color: Sky.cursorBody
            Text {
                id: caption
                width: parent.width - 28
                anchors.centerIn: parent
                text: agentCursor.label
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: Sky.cursorTagInk
                font: Sky.buttonFont
            }
        }
    }

    // A ripple of the cookie shape where it clicks.
    SkyShape {
        id: rippleShape
        x: pointer.px - width / 2
        y: pointer.py - height / 2
        width: 56
        height: 56
        shape: "cookie12"
        color: Sky.cursorTag
        opacity: 0
        scale: 0.3
        ParallelAnimation {
            id: ripple
            NumberAnimation { target: rippleShape; property: "scale"; from: 0.3; to: 1.3; duration: 520; easing.type: Easing.OutCubic }
            NumberAnimation { target: rippleShape; property: "opacity"; from: 0.45; to: 0; duration: 520; easing.type: Easing.OutCubic }
            NumberAnimation { target: rippleShape; property: "rotation"; from: 0; to: 45; duration: 520 }
        }
    }

    Item {
        id: pointer
        objectName: "agentPointer"

        // Where the tip is drawn: it springs after the cursor's position.
        property bool springs: true
        property real px: agentCursor.position.x
        property real py: agentCursor.position.y
        Behavior on px { enabled: pointer.springs; SpringAnimation { spring: 2.6; damping: 0.36; epsilon: 0.25 } }
        Behavior on py { enabled: pointer.springs; SpringAnimation { spring: 2.6; damping: 0.36; epsilon: 0.25 } }

        // Leans into horizontal motion, as if dragged through the air.
        property real lastX: px
        property real lean: 0
        onPxChanged: {
            lean = Math.max(-8, Math.min(8, (px - lastX) * 0.5))
            lastX = px
        }
        Behavior on lean { SpringAnimation { spring: 3; damping: 0.4 } }

        x: px
        y: py
        opacity: Math.max(0, Math.min(1, win.presence * 1.5))
        scale: 0.6 + 0.4 * win.presence

        Item {
            id: body
            // The tip sits at the pointer's origin; everything hangs off it.
            rotation: pointer.lean
            transformOrigin: Item.TopLeft

            SequentialAnimation {
                id: squash
                NumberAnimation { target: body; property: "scale"; to: 0.8; duration: 90; easing.type: Easing.OutCubic }
                SpringAnimation { target: body; property: "scale"; to: 1; spring: 6; damping: 0.25 }
            }

            Item {
                id: glowing
                x: -40
                y: -40
                width: 220
                height: 160

                layer.enabled: true
                layer.effect: MultiEffect {
                    autoPaddingEnabled: true
                    shadowEnabled: true
                    shadowColor: Sky.cursorGlow
                    shadowOpacity: 0.85
                    shadowBlur: 1.0
                    blurMax: 32
                    shadowVerticalOffset: 4
                }

                // The arrow: a classic pointer, its left edge upright and
                // a notch in its short side, puffed up with round corners and
                // a light blue rim.
                Shape {
                    id: arrow
                    x: 40
                    y: 40
                    width: 26
                    height: 40
                    preferredRendererType: Shape.CurveRenderer

                    readonly property string outline: "M 0 0 L 0 36 L 8.2 21.8 L 24 27.5 Z"

                    ShapePath {
                        strokeColor: "#A9D3FF"
                        strokeWidth: 7
                        fillColor: "#A9D3FF"
                        joinStyle: ShapePath.RoundJoin
                        capStyle: ShapePath.RoundCap
                        PathSvg { path: arrow.outline }
                    }
                    ShapePath {
                        strokeColor: Sky.cursorBody
                        strokeWidth: 3
                        fillColor: Sky.cursorBody
                        joinStyle: ShapePath.RoundJoin
                        capStyle: ShapePath.RoundCap
                        PathSvg { path: arrow.outline }
                    }
                }

                // The name tag, a little cloud of its own.
                Rectangle {
                    id: tag
                    x: 40 + 20
                    y: 40 + 38
                    width: label.implicitWidth + 24
                    height: 28
                    radius: height / 2
                    gradient: Gradient {
                        GradientStop { position: 0; color: Sky.cursorTag }
                        GradientStop { position: 1; color: Sky.cursorTagEnd }
                    }

                    Text {
                        id: label
                        anchors.centerIn: parent
                        text: "Skyhand"
                        color: Sky.cursorTagInk
                        font.family: Sky.cursorFont
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                    }
                }
            }
        }
    }
}
