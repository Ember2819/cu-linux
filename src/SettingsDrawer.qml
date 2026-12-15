import QtQuick
import QtQuick.Controls.Basic
import Skyhand

// The settings drawer: which agent CLI drives Skyhand, the model it uses, and
// where it works by default. It pops out of the settings button the way the
// prompt drawer pops out of the text button.
Item {
    id: drawer
    objectName: "settingsDrawer"

    // The button it grows out of, and where it opens, in the parent's coordinates.
    property rect from
    property real openX
    property real openY
    property real bob
    // The tail points at the button, wherever the drawer had to open.
    readonly property real tailY: Math.max(14, Math.min(openHeight - 38, from.y + from.height / 2 - openY - 12))

    property real p: backend.settingsOpen ? 1 : 0
    Behavior on p { SpringAnimation { spring: 3.4; damping: 0.3; epsilon: 0.002 } }

    readonly property real openWidth: 320
    readonly property real openHeight: content.implicitHeight + 40

    visible: p > 0.01
    x: from.x + (openX - from.x) * p
    y: from.y + (openY - from.y) * p + bob
    width: Math.max(0, from.width + (openWidth - from.width) * p)
    height: Math.max(0, from.height + (openHeight - from.height) * p)

    onPChanged: if (p > 0.99 && !backend.settingsOpen) modelField.focus = false

    // A choice among a few, as a row of chips.
    component Chips: Row {
        id: chips
        property var options: []
        property string value
        signal picked(string value)
        spacing: 8
        Repeater {
            model: chips.options
            delegate: Rectangle {
                id: chip
                required property var modelData
                readonly property bool selected: chips.value === modelData.value
                objectName: "chip-" + modelData.value
                width: chipLabel.implicitWidth + 28
                height: 34
                radius: height / 2
                color: selected ? Sky.primary : chipHover.hovered ? Sky.containerHover : Sky.container
                scale: chipTap.pressed ? 0.92 : 1
                Behavior on color { ColorAnimation { duration: 160 } }
                Behavior on scale { SpringAnimation { spring: 6; damping: 0.28; epsilon: 0.002 } }

                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.label
                Accessible.checked: selected

                Text {
                    id: chipLabel
                    anchors.centerIn: parent
                    textFormat: Text.PlainText
                    text: chip.modelData.label
                    color: chip.selected ? Sky.primaryInk : Sky.ink
                    font.family: Sky.font
                    font.pixelSize: 14
                    font.weight: Font.Medium
                    font.variableAxes: { "ROND": 100 }
                }
                HoverHandler { id: chipHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { id: chipTap; onTapped: chips.picked(chip.modelData.value) }
            }
        }
    }

    component Heading: Text {
        textFormat: Text.PlainText
        color: Sky.inkSoft
        font.family: Sky.font
        font.pixelSize: 12
        font.weight: Font.DemiBold
        font.letterSpacing: 0.4
        font.variableAxes: { "ROND": 100 }
    }

    CloudBody {
        anchors.fill: parent
        radius: 28
        puffs: [
            { shape: "cookie6", x: 30, y: -24, size: 56, rotation: 20 },
            { shape: "cookie6", x: 78, y: -12, size: 38, rotation: 40 },
            { shape: "cookie6", x: 6, y: -8, size: 32, rotation: 5 },
            { shape: "triangle", x: drawer.width - 10, y: drawer.tailY * drawer.p + 22 * (1 - drawer.p), size: 24, rotation: 90 }
        ]
    }

    Item {
        anchors.fill: parent
        clip: true
        opacity: Math.max(0, Math.min(1, (drawer.p - 0.55) / 0.45))

        Column {
            id: content
            x: 20
            y: 20
            width: drawer.openWidth - 40
            spacing: 8

            Text {
                textFormat: Text.PlainText
                text: qsTr("Settings")
                color: Sky.ink
                font.family: Sky.font
                font.pixelSize: 20
                font.weight: Font.DemiBold
                font.variableAxes: { "ROND": 100 }
                bottomPadding: 4
            }

            Heading { text: qsTr("Agent") }
            Chips {
                objectName: "backendChips"
                options: [{ value: "codex", label: "Codex" }, { value: "opencode", label: "OpenCode" }]
                value: settings.backend
                onPicked: value => settings.backend = value
            }

            Item { width: 1; height: 6 }
            Heading { text: qsTr("Model") }
            Rectangle {
                width: parent.width
                height: 40
                radius: 20
                color: Sky.containerLow
                border.color: modelField.activeFocus ? Sky.primary : Sky.cloudEdge
                border.width: modelField.activeFocus ? 2 : 1

                TextField {
                    id: modelField
                    objectName: "modelField"
                    anchors.fill: parent
                    leftPadding: 16
                    rightPadding: 16
                    verticalAlignment: TextInput.AlignVCenter
                    text: settings.model
                    // The CLI's own default when none is picked.
                    placeholderText: {
                        const fallback = models.defaultModel(settings.backend)
                        return fallback ? qsTr("Default: %1").arg(fallback)
                                        : settings.backend === "codex" ? qsTr("Codex's default") : qsTr("provider/model")
                    }
                    placeholderTextColor: Sky.inkFaint
                    color: Sky.ink
                    selectionColor: Sky.selection
                    selectedTextColor: Sky.ink
                    font.family: Sky.font
                    font.pixelSize: 15
                    font.variableAxes: { "ROND": 100 }
                    background: null
                    onEditingFinished: settings.model = text
                    // Saved as it's typed, so the vision line below keeps up.
                    onTextEdited: settings.model = text
                }
            }

            Text {
                id: vision
                objectName: "visionStatus"
                width: parent.width
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                font.family: Sky.font
                font.pixelSize: 13
                font.variableAxes: { "ROND": 100 }
                // Bound to the catalog's revision, so it updates once it loads.
                readonly property string answer: models.revision >= 0 ? models.vision(settings.backend, settings.model) : ""
                readonly property bool codexDefault: settings.backend === "codex"
                                                      && models.resolvedModel(settings.backend, settings.model) === ""
                color: answer === "no" || (answer === "unknown" && !codexDefault) ? Sky.problem : Sky.inkSoft
                text: answer === "yes" || codexDefault ? qsTr("Sees images, so it can use the screen.")
                    : answer === "no" ? qsTr("Can't see images. Skyhand needs a model with vision.")
                    : qsTr("Not in the model catalog, so Skyhand can't tell whether it sees.")
            }

            Item { width: 1; height: 6 }
            Heading { text: qsTr("Works in") }
            Chips {
                objectName: "workplaceChips"
                options: [{ value: "agent-workspace", label: qsTr("Its own workspace") },
                          { value: "screen", label: qsTr("My screen") }]
                value: settings.workplace
                onPicked: value => settings.workplace = value
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: Sky.inkFaint
                font.family: Sky.font
                font.pixelSize: 12
                font.variableAxes: { "ROND": 100 }
                text: qsTr("A prompt can still say where: \"on my screen\" or \"in its own workspace\".")
            }
        }
    }
}
