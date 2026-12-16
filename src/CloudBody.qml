import QtQuick
import Skyhand

// The cloud the pill and the drawers are made of: a rounded body with
// cookie-shaped puffs bulging out of it. Flat, the Dither way: one surface
// and a 1px hairline round the whole outline, puffs and all, instead of a
// glow. The hairline is everything drawn a pixel larger in the line's colour,
// under the body, so only the outer edge shows.
Item {
    id: root

    property real radius: 28
    // Puffs bulging out of the body: { shape, x, y, size, rotation }, in the
    // body's coordinates.
    property var puffs: []

    component Silhouette: Item {
        id: silhouette
        property color fill
        property real grow: 0

        Rectangle {
            x: -silhouette.grow
            y: -silhouette.grow
            width: root.width + 2 * silhouette.grow
            height: root.height + 2 * silhouette.grow
            radius: Math.min(root.radius, root.width / 2, root.height / 2) + silhouette.grow
            color: silhouette.fill
            Behavior on color { ColorAnimation { duration: 160 } }
        }

        Repeater {
            model: root.puffs
            delegate: SkyShape {
                required property var modelData
                x: modelData.x - silhouette.grow
                y: modelData.y - silhouette.grow
                width: modelData.size + 2 * silhouette.grow
                height: modelData.size + 2 * silhouette.grow
                rotation: modelData.rotation || 0
                shape: modelData.shape
                color: silhouette.fill
            }
        }
    }

    Silhouette { fill: Sky.edge; grow: 1 }
    Silhouette { fill: Sky.body }
}
