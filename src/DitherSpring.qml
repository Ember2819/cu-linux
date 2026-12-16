import QtQuick
import Skyhand

// One of Dither's named springs: snappy, gentle, sheet, bouncy, springy or
// press (see share/dither/dither.tokens.json).
SpringAnimation {
    property string kind: "snappy"
    spring: Dither.springs[kind].spring
    damping: Dither.springs[kind].damping
    epsilon: 0.002
}
