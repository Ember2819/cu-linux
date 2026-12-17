import QtQuick
import QtQuick.Controls.Basic
import Skyhand

// A transparent overlay on the right edge of the screen. Only the pill and the
// open drawer take the pointer (see `region`); clicks anywhere else fall
// through to the windows underneath.
Window {
    id: win

    width: 460
    height: 600
    visible: false
    color: "transparent"
    flags: Qt.FramelessWindowHint
    title: "Skyhand"

    readonly property int gap: 14

    // 1 on screen, 0 slid off the right edge. The window unmaps once it's off,
    // so a hidden pill neither shows nor catches anything.
    property real reveal: backend.shown ? 1 : 0
    Behavior on reveal { DitherSpring { kind: "sheet"; epsilon: 0.004 } }
    onRevealChanged: if (!backend.shown && reveal <= 0.02) win.visible = false

    Connections {
        target: backend
        function onShownChanged() { if (backend.shown) win.visible = true }
        function onDrawerOpenChanged() {
            if (backend.drawerOpen) {
                win.requestActivate()
                prompt.forceActiveFocus()
            }
        }
    }

    // Balloons drift: the whole thing bobs a few pixels, slowly.
    property real bob: 0
    SequentialAnimation on bob {
        running: win.visible
        loops: Animation.Infinite
        NumberAnimation { from: 0; to: -4; duration: 2400; easing.type: Easing.InOutSine }
        NumberAnimation { from: -4; to: 0; duration: 2400; easing.type: Easing.InOutSine }
    }

    // The input region: the pill, and the drawer while it's open, with room for
    // the bob and the press bounce.
    readonly property var region: {
        const pad = 10
        const rects = [Qt.rect(pill.x - pad, pill.restY - pad, pill.width + 2 * pad, pill.height + 2 * pad)]
        if (backend.drawerOpen || drawer.p > 0.01)
            rects.push(Qt.rect(drawer.openX - pad, drawer.openY - pad, drawer.openWidth + 2 * pad, drawer.openHeight + 2 * pad))
        if (backend.settingsOpen || settingsDrawer.p > 0.01)
            rects.push(Qt.rect(settingsDrawer.openX - pad, settingsDrawer.openY - pad,
                               settingsDrawer.openWidth + 2 * pad, settingsDrawer.openHeight + 2 * pad))
        return rects
    }
    onRegionChanged: backend.setInputRegion(region)
    Component.onCompleted: backend.setInputRegion(region)

    Shortcut {
        sequence: "Escape"
        enabled: backend.drawerOpen || backend.settingsOpen
        onActivated: {
            backend.closeDrawer()
            backend.closeSettings()
        }
    }

    Shortcut {
        sequence: "Ctrl+D"
        enabled: backend.drawerOpen
        onActivated: backend.toggleDictation()
    }

    // `omarchy agent look` grabs the window offscreen, where nothing is behind
    // it; a desktop-ish backdrop shows the pill as it looks on screen.
    Rectangle {
        anchors.fill: parent
        visible: lookMode
        gradient: Gradient {
            GradientStop { position: 0; color: "#253247" }
            GradientStop { position: 1; color: "#141b27" }
        }
    }

    Item {
        id: stage
        anchors.fill: parent
        opacity: Math.max(0, Math.min(1, win.reveal * 1.4))
        transform: Translate { x: (1 - win.reveal) * 180 }

        // The prompt drawer drops out from behind the text button: it grows
        // from that button's rectangle to its own, springing a little past.
        Item {
            id: drawer
            objectName: "drawer"

            property real p: backend.drawerOpen ? 1 : 0
            Behavior on p {
                enabled: !(agent.running && agent.onScreen && !agent.paused)
                DitherSpring { kind: "springy" }
            }

            readonly property real openWidth: 320
            readonly property real openHeight: scroller.y + scroller.height + 10 + 44 + 16
            readonly property real openX: pill.x - win.gap - openWidth
            readonly property real openY: Math.min(pill.restY + textButton.y - 6, win.height - openHeight - 24)
            readonly property real tailY: fromY + textButton.height / 2 - openY - 12
            readonly property real fromX: pill.x + textButton.x
            readonly property real fromY: pill.restY + textButton.y

            visible: p > 0.01
            x: fromX + (openX - fromX) * p
            y: fromY + (openY - fromY) * p + win.bob
            width: Math.max(0, textButton.width + (openWidth - textButton.width) * p)
            height: Math.max(0, textButton.height + (openHeight - textButton.height) * p)
            Behavior on height { enabled: drawer.p > 0.99; DitherSpring { kind: "snappy"; epsilon: 0.25 } }

            CloudBody {
                anchors.fill: parent
                radius: 28
                // Cloud puffs along the top, and a triangle tail pointing at the pill.
                puffs: [
                    { shape: "cookie6", x: 22, y: -26, size: 60, rotation: 10 },
                    { shape: "cookie6", x: 70, y: -14, size: 42, rotation: 35 },
                    { shape: "cookie6", x: 4, y: -8, size: 34, rotation: 50 },
                    { shape: "triangle", x: drawer.width - 10, y: drawer.tailY, size: 24, rotation: 90 }
                ]
            }

            // What's inside develops in Bayer order as the drawer opens.
            DitherFade {
                id: drawerContent
                anchors.fill: parent
                clip: true
                amount: Math.max(0, Math.min(1, (drawer.p - 0.55) / 0.45))

                // Show where input will go before sending. Tap a selected
                // override again to return to automatic prompt routing.
                Row {
                    id: modes
                    x: 18; y: 16
                    spacing: 6
                    readonly property string selection: {
                        const refresh = [agent.running, agent.mode, agent.inConversation, settings.workplace]
                        return agent.mode === "guide" ? "guide" : agent.targetFor(prompt.text)
                    }
                    Repeater {
                        model: [{ key: "agent-workspace", title: qsTr("Workspace") },
                                { key: "screen", title: qsTr("My screen") },
                                { key: "guide", title: qsTr("Guide me") }]
                        delegate: Rectangle {
                            id: mode
                            required property var modelData
                            objectName: "mode-" + modelData.key
                            readonly property bool selected: modes.selection === modelData.key
                            width: 90
                            height: 32
                            radius: selected ? 10 : 16
                            enabled: !agent.running
                            color: selected ? Sky.primary : modeHover.hovered ? Sky.containerHover : Sky.containerLow
                            border.color: selected ? Sky.primary : Sky.edge
                            Behavior on radius { DitherSpring { kind: "snappy" } }
                            Behavior on color { ColorAnimation { duration: 140 } }
                            function pick() {
                                agent.mode = agent.mode === modelData.key ? "" : modelData.key
                                prompt.forceActiveFocus()
                            }
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: modelData.title
                            Accessible.checked: selected
                            Accessible.onPressAction: if (enabled) pick()
                            Text {
                                anchors.centerIn: parent
                                width: parent.width - 8
                                horizontalAlignment: Text.AlignHCenter
                                font: Sky.smallFont
                                fontSizeMode: Text.Fit
                                minimumPixelSize: 10
                                color: mode.selected ? Sky.primaryInk : Sky.inkSoft
                                text: mode.modelData.title
                            }
                            HoverHandler { id: modeHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: mode.pick() }
                        }
                    }
                }

                ScrollView {
                    id: response
                    objectName: "response"
                    x: 20; y: modes.y + modes.height + 14
                    width: drawer.openWidth - 40
                    visible: reply.text.length > 0
                    height: visible ? Math.min(164, reply.implicitHeight) : 0
                    clip: true
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    TextArea {
                        id: reply
                        objectName: "reply"
                        text: agent.problem || agent.answer
                        onTextChanged: cursorPosition = 0
                        textFormat: TextEdit.PlainText
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.Wrap
                        padding: 0
                        rightPadding: 8
                        background: null
                        selectionColor: Sky.selection
                        selectedTextColor: Sky.ink
                        color: agent.problem ? Sky.problem : Sky.ink
                        font: Sky.bodyFont
                    }
                }

                ScrollView {
                    id: scroller
                    x: 20
                    y: response.y + response.height + (response.visible ? 14 : 0)
                    width: drawer.openWidth - 40
                    height: Math.min(164, Math.max(64, prompt.implicitHeight))

                    TextArea {
                        id: prompt
                        objectName: "prompt"
                        property int lastLength: 0

                        placeholderText: agent.running ? qsTr("Change direction…")
                            : agent.mode === "guide" ? qsTr("What should I point out?") : qsTr("What should I do?")
                        placeholderTextColor: Sky.inkFaint
                        color: Sky.ink
                        selectionColor: Sky.selection
                        selectedTextColor: Sky.ink
                        wrapMode: TextEdit.Wrap
                        padding: 0
                        font: Sky.promptFont
                        background: null

                        onTextChanged: {
                            // More than a keystroke at once is the dictation
                            // app typing or pasting what it heard.
                            if (backend.listening && length - lastLength > 1)
                                backend.dictationArrived()
                            lastLength = length
                        }
                        Keys.onPressed: event => {
                            if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                                    && !(event.modifiers & Qt.ShiftModifier)) {
                                if (prompt.text.trim().length)
                                    send.clicked()
                                else if (agent.paused)
                                    agent.resume()
                                event.accepted = true
                            }
                        }
                    }
                }

                Text {
                    id: status
                    objectName: "status"
                    anchors.left: parent.left
                    anchors.leftMargin: 20
                    anchors.right: pause.visible ? pause.left : send.left
                    anchors.rightMargin: 12
                    anchors.verticalCenter: send.verticalCenter
                    wrapMode: Text.Wrap
                    maximumLineCount: 3
                    elide: Text.ElideRight
                    font: Sky.smallFont
                    textFormat: Text.PlainText
                    color: backend.problem || workspaces.problem ? Sky.problem
                         : agent.running ? Sky.primary : Sky.inkSoft
                    text: backend.problem ? qsTr("Dictation didn't work: %1").arg(backend.problem)
                        : workspaces.problem ? qsTr("Hyprland said: %1").arg(workspaces.problem)
                        : backend.listening ? qsTr("Listening… tap the mic when you're done")
                        : agent.paused ? qsTr("Paused · Enter to resume")
                        : agent.running && agent.workspace ? qsTr("%1… tap to watch on %2").arg(agent.status).arg(agent.workspace)
                        : agent.running ? qsTr("%1…").arg(agent.status)
                        : agentCursor.label ? qsTr("Tap to clear highlight")
                        : agent.inConversation ? qsTr("Ask a follow-up, or tap here to start over")
                        : agent.mode === "guide" ? qsTr("Points things out without clicking")
                        : qsTr("Enter sends, Shift+Enter for a new line")

                    // Running on an agent workspace, the status takes you
                    // there; between prompts, it starts a new conversation.
                    readonly property bool tappable: (agent.running && !agent.paused && agent.workspace !== "")
                                                     || (!agent.running && (agent.inConversation || agentCursor.label.length > 0))
                    TapHandler {
                        enabled: status.tappable
                        onTapped: {
                            if (agent.running) agent.focusWorkspace()
                            else if (agentCursor.label) agentCursor.clearHighlight()
                            else agent.startOver()
                        }
                    }
                    HoverHandler {
                        enabled: status.tappable
                        cursorShape: Qt.PointingHandCursor
                    }
                }

                SkyButton {
                    id: pause
                    objectName: "pause"
                    visible: agent.running
                    anchors.right: send.left
                    anchors.rightMargin: 6
                    anchors.verticalCenter: send.verticalCenter
                    width: 38; height: 38
                    shape: "cookie6"
                    icon: agent.paused ? Sky.iconPlay : Sky.iconPause
                    label: agent.paused ? qsTr("Resume") : qsTr("Pause")
                    onClicked: agent.paused ? agent.resume() : agent.pause()
                }

                SkyButton {
                    id: send
                    objectName: "send"
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 16
                    width: 44
                    height: 44
                    // A draft steers the running task. Stop stays on the pill.
                    readonly property bool stopping: agent.running && prompt.text.trim().length === 0
                    shape: "gem"
                    activeShape: "square"
                    active: stopping
                    icon: stopping ? Sky.iconStop : Sky.iconSend
                    iconSize: 22
                    fill: Sky.primary
                    fillHover: Sky.primaryHover
                    activeFill: Sky.primary
                    ink: Sky.primaryInk
                    label: stopping ? qsTr("Stop the agent") : qsTr("Send")
                    enabled: agent.running || prompt.text.trim().length > 0
                    onClicked: {
                        if (!enabled)
                            return
                        if (stopping) {
                            agent.stop()
                            return
                        }
                        backend.submit(prompt.text)
                        if (!agent.problem)
                            prompt.clear()
                    }
                }
            }
        }

        SettingsDrawer {
            id: settingsDrawer
            from: Qt.rect(pill.x + settingsSlot.x + settingsButton.x, pill.restY + settingsSlot.y + settingsButton.y,
                          settingsButton.width, settingsButton.height)
            openX: pill.x - win.gap - openWidth
            // Opens level with its button, but never off the bottom of the window.
            openY: Math.min(pill.restY + settingsSlot.y - 6, win.height - openHeight - 24)
            bob: win.bob
        }

        // The pill: the mic, the text button, a new agent workspace, settings,
        // and hide.
        Item {
            id: pill
            objectName: "pill"

            readonly property real restY: (win.height - height) / 2

            width: 76
            height: column.height + 28
            x: win.width - width - win.gap
            y: restY + win.bob

            CloudBody {
                anchors.fill: parent
                radius: width / 2
            }

            Column {
                id: column
                x: (pill.width - width) / 2
                y: 14
                spacing: 12

                Item {
                    width: 56
                    height: 56

                    // While listening, ripples of the mic's shape spread out
                    // from it, dissolving as they go.
                    Repeater {
                        model: 2
                        delegate: DitherFade {
                            id: ripple
                            required property int index
                            anchors.fill: parent
                            visible: backend.listening
                            amount: 0
                            SkyShape {
                                id: rippleShape
                                anchors.fill: parent
                                shape: "cookie12"
                                color: Sky.primary
                            }
                            ParallelAnimation {
                                running: backend.listening
                                loops: Animation.Infinite
                                NumberAnimation { target: ripple; property: "scale"; from: 1; to: 1.5; duration: 1600; easing.type: Easing.OutCubic }
                                NumberAnimation { target: ripple; property: "amount"; from: 0.5; to: 0; duration: 1600; easing.type: Easing.OutCubic }
                                NumberAnimation { target: rippleShape; property: "rotation"; from: ripple.index * 30; to: ripple.index * 30 + 60; duration: 1600 }
                            }
                        }
                    }

                    SkyButton {
                        id: micButton
                        objectName: "micButton"
                        anchors.fill: parent
                        shape: "cookie9"
                        activeShape: "clover8"
                        active: backend.listening
                        icon: Sky.iconMic
                        label: backend.listening ? qsTr("Stop dictating") : qsTr("Dictate a prompt")
                        onClicked: backend.toggleDictation()
                    }
                }

                SkyButton {
                    id: textButton
                    objectName: "textButton"
                    shape: "cookie6"
                    activeShape: "square"
                    active: backend.drawerOpen
                    icon: Sky.iconText
                    label: backend.drawerOpen ? qsTr("Close the prompt") : qsTr("Type a prompt")
                    onClicked: backend.toggleDrawer()

                    // While the agent works out of sight, soft ripples spread
                    // from the button that opens its drawer.
                    Repeater {
                        model: 2
                        delegate: DitherFade {
                            id: working
                            required property int index
                            anchors.fill: parent
                            z: -1
                            visible: agent.running && !backend.drawerOpen
                            amount: 0
                            SkyShape {
                                id: workingShape
                                anchors.fill: parent
                                shape: "cookie6"
                                color: Sky.primary
                            }
                            ParallelAnimation {
                                running: working.visible
                                loops: Animation.Infinite
                                NumberAnimation { target: working; property: "scale"; from: 1; to: 1.45; duration: 1800; easing.type: Easing.OutCubic }
                                NumberAnimation { target: working; property: "amount"; from: 0.45; to: 0; duration: 1800; easing.type: Easing.OutCubic }
                                NumberAnimation { target: workingShape; property: "rotation"; from: working.index * 30; to: working.index * 30 + 60; duration: 1800 }
                            }
                        }
                    }
                }

                // A workspace for an agent, opened beside the user's own
                // without switching to it; it shows in blue on the bar.
                Item {
                    width: 56
                    height: 48
                    SkyButton {
                        id: workspaceButton
                        objectName: "workspaceButton"
                        anchors.centerIn: parent
                        width: 46
                        height: 46
                        shape: "gem"
                        fill: Sky.container
                        fillHover: Sky.containerHover
                        active: agent.running
                        activeShape: "square"
                        icon: agent.running ? Sky.iconStop : agentCursor.label ? Sky.iconClose : Sky.iconWorkspace
                        iconSize: 21
                        label: agent.running ? qsTr("Stop the agent") : agentCursor.label
                            ? qsTr("Clear highlight") : qsTr("New agent workspace")
                        onClicked: {
                            if (agent.running) agent.stop()
                            else if (agentCursor.label) agentCursor.clearHighlight()
                            else workspaces.create()
                        }
                    }
                }

                Item {
                    id: settingsSlot
                    width: 56
                    height: 48
                    SkyButton {
                        id: settingsButton
                        objectName: "settingsButton"
                        anchors.centerIn: parent
                        width: 46
                        height: 46
                        shape: "clover4"
                        activeShape: "clover8"
                        active: backend.settingsOpen
                        fill: Sky.container
                        fillHover: Sky.containerHover
                        icon: Sky.iconSettings
                        iconSize: 20
                        label: backend.settingsOpen ? qsTr("Close settings") : qsTr("Settings")
                        onClicked: backend.toggleSettings()
                    }

                    // An update is out.
                    Rectangle {
                        objectName: "updateDot"
                        visible: updater.state === "available"
                        x: settingsButton.x + settingsButton.width - 12
                        y: settingsButton.y + 2
                        width: 12
                        height: 12
                        radius: 6
                        color: Sky.primary
                        border.color: Sky.body
                        border.width: 2
                    }
                }

                Item {
                    width: 56
                    height: 44
                    SkyButton {
                        id: hideButton
                        objectName: "hideButton"
                        anchors.centerIn: parent
                        width: 40
                        height: 40
                        shape: "hexagon"
                        fill: Sky.containerLow
                        fillHover: Sky.containerLowHover
                        ink: Sky.inkSoft
                        icon: Sky.iconHide
                        iconSize: 20
                        label: qsTr("Hide Skyhand")
                        onClicked: backend.hide()
                    }
                }
            }
        }
    }
}
