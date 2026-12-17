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
    Behavior on p { DitherSpring { kind: "springy" } }

    property string tab: "agent"
    onTabChanged: if (tab !== "actions" && preferences) settings.instructions = preferences.text

    readonly property real openWidth: 320
    readonly property real openHeight: content.implicitHeight + 40

    visible: p > 0.01
    x: from.x + (openX - from.x) * p
    y: from.y + (openY - from.y) * p + bob
    width: Math.max(0, from.width + (openWidth - from.width) * p)
    height: Math.max(0, from.height + (openHeight - from.height) * p)
    // Switching pages, it grows or shrinks to fit, springily.
    Behavior on height { enabled: drawer.p > 0.99; DitherSpring { kind: "snappy"; epsilon: 0.25 } }

    // Ctrl+Tab goes to the next page.
    readonly property var tabs: ["agent", "actions", "app", "look"]
    Shortcut {
        sequence: "Ctrl+Tab"
        enabled: backend.settingsOpen
        onActivated: drawer.tab = drawer.tabs[(drawer.tabs.indexOf(drawer.tab) + 1) % drawer.tabs.length]
    }

    Connections {
        target: backend
        function onSettingsOpenChanged() {
            if (backend.settingsOpen)
                integration.refresh()
            else
                settings.instructions = preferences.text
        }
    }

    onPChanged: if (p > 0.99 && !backend.settingsOpen) modelField.focus = false

    // A choice among a few, as a row of Dither chips: outlined at rest, and
    // filled with the accent and squared off a little when picked.
    component Chips: Row {
        id: chips
        property var options: []
        property int extra: 28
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
                width: chipLabel.implicitWidth + chips.extra
                height: 34
                radius: selected ? height * 0.28 : chipTap.pressed ? height * 0.22 : height / 2
                color: selected ? Sky.primary : chipHover.hovered ? Sky.containerHover : "transparent"
                border.width: 1
                border.color: selected ? Sky.primary : Sky.edge
                scale: chipTap.pressed ? Dither.pressScale.chip : 1
                Behavior on color { ColorAnimation { duration: 160 } }
                Behavior on radius { DitherSpring { kind: "springy"; epsilon: 0.05 } }
                Behavior on scale { DitherSpring { kind: "press" } }

                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.label
                Accessible.checked: selected

                Text {
                    id: chipLabel
                    anchors.centerIn: parent
                    textFormat: Text.PlainText
                    text: chip.modelData.label
                    color: chip.selected ? Sky.primaryInk : Sky.inkSoft
                    font: Sky.buttonFont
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
        font: Sky.smallFont
    }

    // A button with words on it: filled with the accent, or tonal.
    component PillButton: Rectangle {
        id: pillButton
        property string text
        property bool primary: false
        signal clicked()
        width: pillLabel.implicitWidth + 32
        height: Dither.size.buttonCompact
        radius: pillTap.pressed ? height * 0.24 : height / 2
        opacity: enabled ? 1 : Sky.disabledOpacity
        color: primary ? (pillHover.hovered ? Sky.primaryHover : Sky.primary)
                       : (pillHover.hovered ? Sky.containerHover : Sky.container)
        border.width: primary ? 0 : 1
        border.color: Sky.edge
        scale: pillTap.pressed ? Dither.pressScale.button : 1
        Behavior on radius { DitherSpring { kind: "press"; epsilon: 0.05 } }
        Behavior on scale { DitherSpring { kind: "press" } }
        Accessible.role: Accessible.Button
        Accessible.name: text
        Text {
            id: pillLabel
            anchors.centerIn: parent
            textFormat: Text.PlainText
            text: pillButton.text
            color: pillButton.primary ? Sky.primaryInk : Sky.ink
            font: Sky.buttonFont
        }
        HoverHandler { id: pillHover; cursorShape: Qt.PointingHandCursor }
        TapHandler { id: pillTap; onTapped: if (pillButton.enabled) pillButton.clicked() }
    }

    // A line of words with a Dither switch at its end: a small hollow thumb
    // when off, which grows into a disc carrying a check when on.
    component Toggle: Item {
        id: toggle
        property string text
        property bool checked
        signal toggled()
        width: parent ? parent.width : 0
        height: 36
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
            font: Sky.bodyFont
        }
        Rectangle {
            id: track
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: 54
            height: 32
            radius: height / 2
            color: toggle.checked ? Sky.primary : Dither.colors.high
            border.width: 2
            border.color: toggle.checked ? Sky.primary : Sky.edge
            Behavior on color { ColorAnimation { duration: 160 } }
            Behavior on border.color { ColorAnimation { duration: 160 } }
            Rectangle {
                id: thumb
                property real size: toggleTap.pressed ? (toggle.checked ? 28 : 20) : toggle.checked ? 24 : 16
                width: size
                height: size
                radius: size / 2
                x: (toggle.checked ? 38 : 16) - size / 2
                y: (track.height - size) / 2
                color: toggle.checked ? Sky.primaryInk : Sky.inkFaint
                Behavior on size { DitherSpring { kind: "springy"; epsilon: 0.05 } }
                Behavior on x { DitherSpring { kind: "springy"; epsilon: 0.05 } }
                Behavior on color { ColorAnimation { duration: 160 } }
                Glyph {
                    anchors.centerIn: parent
                    path: Sky.iconCheck
                    size: 14
                    color: Sky.primary
                    opacity: toggle.checked ? 1 : 0
                    scale: toggle.checked ? 1 : 0.6
                    Behavior on opacity { NumberAnimation { duration: 160 } }
                    Behavior on scale { DitherSpring { kind: "springy" } }
                }
            }
        }
        HoverHandler { cursorShape: Qt.PointingHandCursor }
        TapHandler { id: toggleTap; onTapped: toggle.toggled() }
    }

    // Upper-case mono, as Dither labels a group.
    component Heading: Text {
        textFormat: Text.PlainText
        color: Sky.inkSoft
        font: Sky.overlineFont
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

    // What's inside develops in Bayer order as the drawer opens.
    DitherFade {
        anchors.fill: parent
        clip: true
        amount: Math.max(0, Math.min(1, (drawer.p - 0.55) / 0.45))

        Column {
            id: content
            x: 20
            y: 20
            width: drawer.openWidth - 40
            spacing: 8

            Item {
                id: header
                width: parent.width
                // The pages go under the title when they don't fit beside it.
                readonly property bool beside: title.implicitWidth + 12 + tabChips.implicitWidth <= width
                height: beside ? 40 : 44 + tabChips.height + 8
                Text {
                    id: title
                    y: (40 - height) / 2
                    textFormat: Text.PlainText
                    text: qsTr("Settings")
                    color: Sky.ink
                    font: Sky.titleFont
                }
                // Compact tabs leave room for translated names.
                Chips {
                    id: tabChips
                    objectName: "tabChips"
                    extra: 18
                    spacing: 5
                    x: header.beside ? header.width - width : 0
                    y: header.beside ? (40 - height) / 2 : 44
                    options: [{ value: "agent", label: qsTr("Agent") },
                              { value: "actions", label: qsTr("Actions") },
                              { value: "app", label: updater.state === "available" ? qsTr("App •") : qsTr("App") },
                              { value: "look", label: qsTr("Look") }]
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
                // A Dither field: a surface with a hairline, raised and
                // ringed with the accent while typing.
                Rectangle {
                    width: parent.width
                    height: 44
                    radius: height / 2
                    color: modelField.activeFocus ? Sky.container : Sky.containerLow
                    border.color: modelField.activeFocus ? Sky.primary : Dither.colors.hairline
                    border.width: modelField.activeFocus ? 2 : 1
                    Behavior on color { ColorAnimation { duration: 160 } }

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
                        font: Sky.bodyFont
                        background: null
                        onEditingFinished: settings.model = text
                        // Saved as it's typed, so the vision line below keeps up.
                        onTextEdited: settings.model = text
                    }
                }

                Note {
                    id: vision
                    objectName: "visionStatus"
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

            Column {
                width: parent.width
                spacing: 8
                visible: drawer.tab === "actions"
                Heading { text: qsTr("Action speed") }
                Chips {
                    extra: 20
                    options: [{ value: "fast", label: qsTr("Fast") },
                              { value: "balanced", label: qsTr("Balanced") },
                              { value: "deliberate", label: qsTr("Deliberate") }]
                    value: settings.actionSpeed
                    onPicked: value => settings.actionSpeed = value
                }
                Note { text: qsTr("Controls pointer travel and the wait for apps to respond.") }
                Item { width: 1; height: 6 }
                Heading { text: qsTr("Custom instructions") }
                ScrollView {
                    width: parent.width; height: 126
                    clip: true
                    TextArea {
                        id: preferences
                        objectName: "preferences"
                        padding: 14
                        text: settings.instructions
                        placeholderText: qsTr("For example, use Firefox for browsing.")
                        wrapMode: TextEdit.Wrap
                        color: Sky.ink
                        font: Sky.bodyFont
                        placeholderTextColor: Sky.inkFaint
                        selectionColor: Sky.selection
                        selectedTextColor: Sky.ink
                        onTextChanged: if (length > 1000) remove(1000, length)
                        onActiveFocusChanged: if (!activeFocus) settings.instructions = text
                        background: Rectangle {
                            radius: 16
                            color: Sky.containerLow
                            border.color: preferences.activeFocus ? Sky.primary : Sky.edge
                        }
                    }
                }
                Note { text: qsTr("Included with every request. Leave out passwords and private details.") }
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
                    font: Sky.bodyFont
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
                    font: Sky.bodyFont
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
            // The look page: Dither's light and dark, and its palettes.
            Column {
                width: parent.width
                spacing: 8
                visible: drawer.tab === "look"

                Heading { text: qsTr("Appearance") }
                Chips {
                    objectName: "appearanceChips"
                    options: [{ value: "system", label: qsTr("System") },
                              { value: "light", label: qsTr("Light") },
                              { value: "dark", label: qsTr("Dark") }]
                    value: settings.appearance
                    onPicked: value => settings.appearance = value
                }
                Note {
                    objectName: "appearanceNote"
                    visible: settings.appearance === "system"
                    text: Dither.dark ? qsTr("Follows your desktop's theme, which is dark now.")
                                      : qsTr("Follows your desktop's theme, which is light now.")
                }

                Item { width: 1; height: 6 }
                Heading { text: qsTr("Palette") }
                Row {
                    objectName: "paletteSwatches"
                    spacing: 8
                    Repeater {
                        model: Dither.palettes
                        delegate: SkyButton {
                            required property string modelData
                            objectName: "palette-" + modelData
                            width: 36
                            height: 36
                            shape: "cookie9"
                            activeShape: "clover8"
                            active: settings.palette === modelData
                            fill: Dither.swatch(modelData)
                            fillHover: Dither.tint(fill, Sky.ink, Sky.stateTint)
                            activeFill: fill
                            icon: active ? Sky.iconCheck : ""
                            iconSize: 18
                            activeInk: Sky.primaryInk
                            label: modelData.charAt(0).toUpperCase() + modelData.slice(1)
                            onClicked: settings.palette = modelData
                        }
                    }
                }
                Note {
                    objectName: "paletteName"
                    readonly property string name: settings.palette
                    text: qsTr("%1, from Dither").arg(name.charAt(0).toUpperCase() + name.slice(1))
                }
            }
        }
    }
}
