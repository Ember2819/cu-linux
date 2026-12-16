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

    property string tab: "agent"

    readonly property real openWidth: 320
    readonly property real openHeight: content.implicitHeight + 40

    visible: p > 0.01
    x: from.x + (openX - from.x) * p
    y: from.y + (openY - from.y) * p + bob
    width: Math.max(0, from.width + (openWidth - from.width) * p)
    height: Math.max(0, from.height + (openHeight - from.height) * p)
    // Switching pages, it grows or shrinks to fit, springily.
    Behavior on height { enabled: drawer.p > 0.99; SpringAnimation { spring: 4; damping: 0.4 } }

    // Ctrl+Tab goes to the other page.
    Shortcut {
        sequence: "Ctrl+Tab"
        enabled: backend.settingsOpen
        onActivated: drawer.tab = drawer.tab === "agent" ? "app" : "agent"
    }

    Connections {
        target: backend
        function onSettingsOpenChanged() {
            if (backend.settingsOpen)
                integration.refresh()
        }
    }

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

    component Note: Text {
        width: parent ? parent.width : 0
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        color: Sky.inkFaint
        font.family: Sky.font
        font.pixelSize: 12
        font.variableAxes: { "ROND": 100 }
    }

    // A button with words on it.
    component PillButton: Rectangle {
        id: pillButton
        property string text
        property bool primary: false
        signal clicked()
        width: pillLabel.implicitWidth + 32
        height: 36
        radius: height / 2
        opacity: enabled ? 1 : 0.5
        color: primary ? (pillHover.hovered ? Sky.primaryHover : Sky.primary)
                       : (pillHover.hovered ? Sky.containerHover : Sky.container)
        scale: pillTap.pressed ? 0.93 : 1
        Behavior on scale { SpringAnimation { spring: 6; damping: 0.28; epsilon: 0.002 } }
        Accessible.role: Accessible.Button
        Accessible.name: text
        Text {
            id: pillLabel
            anchors.centerIn: parent
            textFormat: Text.PlainText
            text: pillButton.text
            color: pillButton.primary ? Sky.primaryInk : Sky.ink
            font.family: Sky.font
            font.pixelSize: 14
            font.weight: Font.Medium
            font.variableAxes: { "ROND": 100 }
        }
        HoverHandler { id: pillHover; cursorShape: Qt.PointingHandCursor }
        TapHandler { id: pillTap; onTapped: if (pillButton.enabled) pillButton.clicked() }
    }

    // A line of words with a switch at its end.
    component Toggle: Item {
        id: toggle
        property string text
        property bool checked
        signal toggled()
        width: parent ? parent.width : 0
        height: 32
        Accessible.role: Accessible.CheckBox
        Accessible.name: text
        Accessible.checked: checked
        Text {
            anchors.left: parent.left
            anchors.right: track.left
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: toggle.text
            color: Sky.ink
            font.family: Sky.font
            font.pixelSize: 14
            font.variableAxes: { "ROND": 100 }
        }
        Rectangle {
            id: track
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: 48
            height: 28
            radius: height / 2
            color: toggle.checked ? Sky.primary : Sky.container
            Behavior on color { ColorAnimation { duration: 160 } }
            Rectangle {
                width: 20
                height: 20
                radius: 10
                y: 4
                x: toggle.checked ? track.width - width - 4 : 4
                color: Sky.cloudTop
                Behavior on x { SpringAnimation { spring: 5; damping: 0.35; epsilon: 0.2 } }
            }
        }
        HoverHandler { cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: toggle.toggled() }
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

            Item {
                width: parent.width
                height: 40
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: qsTr("Settings")
                    color: Sky.ink
                    font.family: Sky.font
                    font.pixelSize: 20
                    font.weight: Font.DemiBold
                    font.variableAxes: { "ROND": 100 }
                }
                // Two pages: the agent, and the app itself.
                Chips {
                    objectName: "tabChips"
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    options: [{ value: "agent", label: qsTr("Agent") },
                              { value: "app", label: updater.state === "available" ? qsTr("App •") : qsTr("App") }]
                    value: drawer.tab
                    onPicked: value => drawer.tab = value
                }
            }

            // The agent page.
            Column {
                width: parent.width
                spacing: 8
                visible: drawer.tab === "agent"

                Heading { text: qsTr("Agent") }
                Chips {
                    objectName: "backendChips"
                    options: [{ value: "codex", label: "Codex" }, { value: "opencode", label: "OpenCode" },
                                { value: "claude", label: "Claude" }]
                    value: settings.backend
                    onPicked: value => settings.backend = value
                }
                Note {
                    objectName: "backendNote"
                    // Looked at again each time the settings open.
                    readonly property bool fresh: backend.settingsOpen
                    readonly property var programs: ({ codex: "codex", opencode: "opencode", claude: "claude" })
                    readonly property var names: ({ codex: "Codex", opencode: "OpenCode", claude: "Claude" })
                    readonly property var packages: ({ codex: "openai-codex", opencode: "opencode", claude: "claude-code" })
                    readonly property string program: programs[settings.backend]
                    readonly property bool present: fresh && integration.installed(program)
                    readonly property bool signedIn: settings.backend === "opencode"
                                                       || (fresh && (settings.backend === "codex" ? integration.codexSignedIn()
                                                                                                  : integration.claudeSignedIn()))
                    visible: !present || !signedIn
                    color: Sky.problem
                    text: !present ? qsTr("%1 isn't installed. Install it with: sudo pacman -S %2")
                                         .arg(names[settings.backend])
                                         .arg(packages[settings.backend])
                                   : settings.backend === "codex"
                                         ? qsTr("Codex isn't signed in yet. Run \"codex login\" in a terminal once.")
                                         : qsTr("Claude isn't signed in yet. Run \"claude\" in a terminal once and log in.")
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
                                            : settings.backend === "codex" ? qsTr("Codex's default")
                                            : settings.backend === "claude" ? qsTr("Claude's default") : qsTr("provider/model")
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

                Note {
                    id: vision
                    objectName: "visionStatus"
                    font.pixelSize: 13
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
                Note {
                    text: qsTr("A prompt can still say where: \"on my screen\" or \"in its own workspace\".")
                }
                Note {
                    objectName: "missingNote"
                    visible: integration.missing.length > 0
                    color: Sky.problem
                    text: qsTr("Missing %1, which the agent needs. Install with: sudo pacman -S %2")
                              .arg(integration.missing.join(", ")).arg(integration.missing.join(" "))
                }
            }

            // The app page.
            Column {
                width: parent.width
                spacing: 8
                visible: drawer.tab === "app"

                Heading { text: qsTr("Shortcut") }
                Note {
                    objectName: "shortcutNote"
                    color: Sky.ink
                    font.pixelSize: 14
                    text: integration.shortcut ? qsTr("%1 shows and hides the pill.").arg(integration.shortcut)
                                               : qsTr("No shortcut yet. Without one, the app launcher brings the pill back after you hide it.")
                }
                PillButton {
                    objectName: "addShortcut"
                    visible: !integration.shortcut
                    primary: true
                    text: qsTr("Add a shortcut")
                    onClicked: integration.addShortcut()
                }
                Note {
                    visible: integration.problem !== ""
                    color: Sky.problem
                    text: integration.problem
                }

                Item { width: 1; height: 6 }
                Toggle {
                    objectName: "startAtLogin"
                    text: qsTr("Start Skyhand when I log in")
                    checked: integration.startAtLogin
                    onToggled: integration.startAtLogin = !integration.startAtLogin
                }

                Item { width: 1; height: 6 }
                Heading { text: qsTr("Updates") }
                Note {
                    objectName: "updateStatus"
                    color: updater.state === "failed" || updater.problem ? Sky.problem : Sky.ink
                    font.pixelSize: 14
                    readonly property string status: {
                        switch (updater.state) {
                        case "checking": return qsTr("Checking for updates…")
                        case "current": return qsTr("You have the latest version.")
                        case "available": return qsTr("Version %1 is out.").arg(updater.latest)
                        case "downloading": return qsTr("Downloading… %1%").arg(Math.round(updater.progress * 100))
                        case "installing": return qsTr("Installing…")
                        case "none": return qsTr("No releases published yet.")
                        case "failed": return qsTr("Couldn't check: %1").arg(updater.problem)
                        case "source": return qsTr("Version %1 is out. This copy was built from source, so pull and rebuild to update.").arg(updater.latest)
                        default: return ""
                        }
                    }
                    text: qsTr("Skyhand %1").arg(updater.version) + (status ? " · " + status : "")
                          + (updater.problem && updater.state !== "failed" ? "\n" + updater.problem : "")
                }
                Row {
                    spacing: 8
                    PillButton {
                        objectName: "installUpdate"
                        visible: updater.state === "available"
                        primary: true
                        text: qsTr("Update and restart")
                        onClicked: updater.install()
                    }
                    PillButton {
                        objectName: "checkUpdates"
                        visible: updater.state !== "available" && updater.state !== "downloading"
                                 && updater.state !== "installing"
                        enabled: updater.state !== "checking"
                        text: qsTr("Check now")
                        onClicked: updater.check()
                    }
                }
                Toggle {
                    objectName: "autoUpdates"
                    text: qsTr("Check for updates every day")
                    checked: settings.checkUpdates
                    onToggled: settings.checkUpdates = !settings.checkUpdates
                }
            }
        }
    }
}
