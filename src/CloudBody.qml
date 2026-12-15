import QtQuick
import QtQuick.Effects
import Skyhand

// The puffy white-to-sky surface the pill and the drawer are made of: a
// rounded body with cookie-shaped puffs bulging out of it, all glowing a soft
// blue together instead of casting a hard shadow.
Item {
    id: root

    property real radius: 28
    // Puffs bulging out of the body: { shape, x, y, size, rotation }, in the
    // body's coordinates. Keep them near the top, where the body is white.
    property var puffs: []

    // Puffs bulge past the body, and a layer draws only inside its item, so
    // the glowing layer is this much larger than the body on every side.
    readonly property real bleed: 32

    Item {
        x: -root.bleed
        y: -root.bleed
        width: root.width + 2 * root.bleed
        height: root.height + 2 * root.bleed

        layer.enabled: true
        layer.effect: MultiEffect {
            autoPaddingEnabled: true
            shadowEnabled: true
            shadowColor: Sky.glow
            shadowOpacity: 0.55
            shadowBlur: 1.0
            blurMax: 40
            shadowVerticalOffset: 8
        }

        Rectangle {
            x: root.bleed
            y: root.bleed
            width: root.width
            height: root.height
            radius: Math.min(root.radius, width / 2, height / 2)
            gradient: Gradient {
                GradientStop { position: 0; color: Sky.cloudTop }
                GradientStop { position: 1; color: Sky.cloudBottom }
            }
        }

        Repeater {
            model: root.puffs
            delegate: SkyShape {
                required property var modelData
                x: root.bleed + modelData.x
                y: root.bleed + modelData.y
                width: modelData.size
                height: modelData.size
                rotation: modelData.rotation || 0
                shape: modelData.shape
                color: Sky.cloudTop
            }
        }
    }
}
