import QtQuick
import QtQuick.Effects
import Skyhand

// Fades its content the Dither way: instead of turning translucent, it
// dissolves cell by cell in the Bayer matrix's order, the way a 1-bit image
// builds up. At `amount` 1 it draws plainly, with no layer; at 0 not at all.
// Content is clipped to this item while it dissolves.
Item {
    id: root

    property real amount: 1
    // Logical pixels to a cell.
    property real cell: Dither.cell.coarse
    default property alias content: holder.data
    // Within a hair of either end counts as the end, so a spring that comes
    // to rest at 0.9999… still drops the layer.
    readonly property real level: amount > 0.995 ? 1 : amount < 0.005 ? 0 : amount

    Item {
        id: holder
        anchors.fill: parent
        visible: root.level > 0
        layer.enabled: root.level < 1
        layer.effect: MultiEffect {
            maskEnabled: true
            maskSource: mask
            // Cells whose threshold is below this are dissolved; with no
            // spread, each is either there or not.
            maskThresholdMin: 1 - root.level
            maskSpreadAtMin: 0
        }
    }

    DitherMask {
        id: mask
        anchors.fill: parent
        cell: root.cell
        visible: false
        layer.enabled: true
        layer.smooth: false
    }
}
