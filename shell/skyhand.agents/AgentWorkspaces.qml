import QtQuick
import QtQuick.Layouts
import Quickshell
import Quickshell.Hyprland
import Quickshell.Io
import qs.Commons
import qs.Ui

// Skyhand's agent workspaces, beside the user's own on the bar and in
// Skyhand's blue, so it's plain which ones an agent is working in. Skyhand
// keeps the list in a state file; each is a Hyprland workspace named agent-N.
// The agent's number shows like a workspace's, and a cloud takes its place on
// the one on screen, as the layout glyph does for the user's own.
BarWidget {
  id: root
  moduleName: "skyhand.agents"

  Translations { id: strings; directory: Qt.resolvedUrl("i18n") }

  // Skyhand's primary blue, a shade lighter so it reads on a dark bar too.
  readonly property color agentBlue: "#4C9BFF"
  readonly property string cloudGlyph: "󰅟"

  property var agents: []

  // The file is Skyhand's, but the shell treats it as untrusted: only names
  // shaped like agent-N, and no more than twenty of them.
  function readAgents(text) {
    var names = []
    try {
      var parsed = JSON.parse(String(text || "{}"))
      var items = parsed && Array.isArray(parsed.workspaces) ? parsed.workspaces : []
      for (var i = 0; i < items.length && names.length < 20; i++) {
        var name = items[i] && typeof items[i].name === "string" ? items[i].name : ""
        if (/^agent-[1-9][0-9]{0,3}$/.test(name) && names.indexOf(name) === -1) names.push(name)
      }
    } catch (error) {
      names = []
    }
    root.agents = names
  }

  FileView {
    path: (Quickshell.env("XDG_STATE_HOME") || Quickshell.env("HOME") + "/.local/state") + "/skyhand/agent-workspaces.json"
    watchChanges: true
    printErrors: false
    onFileChanged: reload()
    onLoaded: root.readAgents(text())
    onLoadFailed: root.readAgents("")
  }

  readonly property var monitor: {
    var window = root.QsWindow.window
    var screen = window ? window.screen : null
    return screen ? Hyprland.monitorFor(screen) : Hyprland.focusedMonitor
  }

  function workspaceNamed(name) {
    var values = Hyprland.workspaces.values
    for (var i = 0; i < values.length; i++) {
      if (values[i].name === name) return values[i]
    }
    return null
  }

  readonly property real trailingGap: root.vertical || root.agents.length === 0 ? 0 : Style.spaceReal(1.5)
  // A gap sets the agents apart from the user's own, as it does visiting ones.
  readonly property real leadingGap: root.vertical || root.agents.length === 0 ? 0 : Style.spaceReal(6)

  visible: root.agents.length > 0
  implicitWidth: root.agents.length > 0 ? grid.implicitWidth + leadingGap + trailingGap : 0
  implicitHeight: root.agents.length > 0 ? grid.implicitHeight : 0

  GridLayout {
    id: grid
    anchors.fill: parent
    anchors.leftMargin: root.leadingGap
    anchors.rightMargin: root.trailingGap
    columns: root.vertical ? 1 : Math.max(1, root.agents.length)
    columnSpacing: root.vertical ? 0 : Style.space(1)
    rowSpacing: root.vertical ? Style.space(2) : 0

    Repeater {
      model: root.agents

      WidgetButton {
        required property string modelData

        readonly property var workspace: root.workspaceNamed(modelData)
        readonly property bool occupied: workspace !== null && workspace.toplevels.values.length > 0
        readonly property bool shown: root.monitor !== null && root.monitor.activeWorkspace !== null
                                      && root.monitor.activeWorkspace.name === modelData
        readonly property string number: modelData.slice("agent-".length)

        bar: root.bar
        text: shown ? root.cloudGlyph : number
        foreground: root.agentBlue
        opacity: occupied || shown ? 1 : 0.7
        horizontalMargin: 6
        verticalPadding: 6
        fixedWidth: root.vertical ? root.barSize : Style.space(20)
        fixedHeight: root.barSize
        tooltipText: strings.t("tooltip").arg(number)
        onPressed: function(mouseButton) {
          if (mouseButton === Qt.RightButton) root.bar.run("skyhand workspace close " + modelData)
          else Hyprland.dispatch("hl.dsp.focus({ workspace = \"name:" + modelData + "\" })")
        }
      }
    }
  }
}
