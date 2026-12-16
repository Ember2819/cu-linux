<img src="assets/icon.svg" width="64" height="64" alt="">

# Skyhand

Computer use for Linux. Skyhand is a floating pill on the right edge of the
screen, above every window. Tell it what to do, by voice through your Omarchy
dictation app or typed into a cloud that drops out of it, and an agent does it:
Codex or OpenCode, driving the computer through Skyhand's tools while a fluffy
cursor of its own shows where it's pointing.

![Skyhand's pill with the prompt drawer open](docs/screenshot.png)

## Install

Skyhand is an Arch package, so on Omarchy it installs like any other app and
pacman brings what it needs (`grim`, `wtype`, `sway`, `layer-shell-qt`):

```
curl -fsSL https://raw.githubusercontent.com/Ember2819/cu-linux/master/install.sh | bash
```

or download `skyhand-<version>-x86_64.pkg.tar.zst` from the
[latest release](https://github.com/Ember2819/cu-linux/releases/latest) and run
`sudo pacman -U skyhand-*.pkg.tar.zst`. Then open Skyhand from the app
launcher. The first time, the settings come out: pick Codex or OpenCode (install
one with `sudo pacman -S openai-codex` or `sudo pacman -S opencode`, and sign
in to it once in a terminal), and add a keyboard shortcut on the App page.

### Updates

Skyhand checks the releases here once a day (turn that off on the App page in
settings). When there's a new one, a dot shows on the settings button, and
**Update and restart** downloads the package, checks it against GitHub's
checksum, installs it with `pkexec pacman -U` (polkit asks for your password;
without a polkit agent, a terminal opens to run `sudo` instead) and restarts
Skyhand. A copy built from source says there's an update but leaves it to you.

- **Mic**: opens the prompt and starts the dictation app you picked with
  `omarchy default dictation` (Superwhisper, Voxtype or Hex), through
  `omarchy dictation toggle`. The words are typed into the prompt. Tap the mic
  again to finish.
- **T**: drops the prompt drawer down from the pill. Tap it again to put it away.
- **New agent workspace** (the square with a plus): opens a workspace for an agent
  beside your own, without switching to it. It shows on the bar in blue.
- **Settings** (the sliders): pops out the settings, like the prompt does.
- **›**: hides the pill. Skyhand keeps running, and the keybinding brings it back.

## The agent

Send a prompt and Skyhand starts the agent CLI you picked in settings with its
tools, and the send button turns into a stop button. The drawer says what the
agent is doing ("Clicking…"), then shows its answer.

- **Codex** runs as `codex exec --json`, read-only, with Skyhand's tools
  pre-approved (headless, it can't ask) and your other MCP servers turned off
  for the run.
- **OpenCode** runs as `opencode run --format json --auto --standalone`, with
  its shell, edit and web-fetch tools denied and your other MCP servers turned
  off. Skyhand's config goes in through `OPENCODE_CONFIG_CONTENT`; your own
  files aren't touched.

The agent gets seven tools, through `skyhand mcp`, an MCP server the CLI
starts, which hands each call to the running Skyhand:

| Tool | What it does |
| --- | --- |
| `screenshot` | Looks at the screen |
| `move_mouse` | Moves the pointer to a point |
| `left_click`, `right_click` | Moves there and clicks |
| `drag` | Presses at one point, moves to another, lets go |
| `type` | Types text (a newline presses Enter) |
| `launch_app` | Opens an app by its name in the launcher |

Coordinates are pixels in the latest screenshot, at most 1280 wide, with faint
lines every 100 pixels numbered along the edges for the model to measure from.
Every action answers with a fresh screenshot, so the agent sees what it did
without asking, and is told to check that each click hit what it meant.

**Only models that can see.** Skyhand works from screenshots, so it checks the
model in [models.dev](https://models.dev)'s catalog (cached for a day in
`~/.cache/skyhand/vision.json`) and refuses one that can't take images, or
that it can't find there. With no model picked it uses the CLI's own default.

**Conversations.** Follow-up prompts carry on the same conversation (`codex
exec resume`, `opencode run --session`), so "now add 13 to that" works. It
starts afresh after half an hour idle, when you switch agent or model, or when
you tap "start over" in the drawer.

**Where it works.** By default the agent gets an *agent desktop*: a nested
sway in a window on an agent workspace, with its own display, pointer and
keyboard. It works there while you keep working, and you can switch to the
workspace (or tap the status line) to watch. Or it works on *your screen*,
moving your real pointer. Pick the default in settings; a prompt can also say
where ("on my screen", "this page", "in its own workspace", "in the
background"). Later prompts reuse the running agent desktop.

On an agent desktop, apps get its display, not yours, and no X display, so an
X11-only app can't open there. Browsers get a profile of their own
(`~/.local/share/skyhand/browsers/`), since a browser already running would
otherwise open the window on your screen. Apps that hand off to a copy
already running over D-Bus (Nautilus, for one) may still open on your screen.

The agent stops short of buying things, sending messages, deleting your
things or entering passwords, and says so instead. The last run's prompt and
the CLI's output are in `~/.local/state/skyhand/last-run.log`.

## The agent's cursor

The agent gets a cursor of its own: a puffy white pointer, with the notch in
its short side, a blue glow and a "Skyhand" tag, drawn beside your real
pointer, never in place of it. It glides to each point rather than jumping,
leans into its turns, and ripples when it clicks. On your screen it lives on a
click-through layer over everything; on an agent desktop `skyhand cursor-host`
draws it there. `skyhand demo` sends it around the screen to look at.

## Settings

Two pages (Ctrl+Tab switches between them), saved in
`~/.config/skyhand/settings.json`.

**Agent**

- **Agent**: Codex or OpenCode, with a note if it isn't installed or Codex
  isn't signed in.
- **Model**: empty for the CLI's default (from `~/.codex/config.toml`, or
  OpenCode's config or the model it last used). OpenCode's are
  `provider/model`. A line underneath says whether it can see.
- **Works in**: its own workspace, or your screen.

**App**

- **Shortcut**: shows the key that brings the pill back, or adds one to
  `~/.config/hypr/bindings.lua` (`Super + H` and `Super + Shift + H`, or the
  next free keys), after backing the file up.
- **Start Skyhand when I log in**: an XDG autostart entry.
- **Updates**: the version, a check, and the update button.

The first time it runs, Skyhand also copies the bar widget into
`~/.config/omarchy/plugins/` and turns it on. If you remove it, it stays gone.

While the agent works with the drawer shut, ripples spread from the text
button; when it finishes, a notification says what it found.

## Agent workspaces

An agent workspace is a Hyprland named workspace (`agent-1`, `agent-2`, ...)
that a persistent workspace rule keeps open while it's empty. Skyhand lists
them in `~/.local/state/skyhand/agent-workspaces.json`. After a Hyprland config
reload, which drops rules added at run time, it puts the rules back.

The `skyhand.agents` bar widget (`shell/skyhand.agents/`) reads that list and
shows each agent workspace in blue right after your own: its number, or a
cloud while it's on screen. Click one to go there, or right-click to close it.
`bin/install-bar-widget` copies the widget into `~/.config/omarchy/plugins/` and
enables it after the workspaces.

It is a Wayland layer-shell surface on the overlay layer, so it floats over
fullscreen windows too. Clicks outside the pill and the drawer pass through to
the windows underneath. A drawer takes the keyboard when it opens, and gives it
up when you click into another window; while the agent types on your screen,
the pill leaves the keyboard alone.

## Keys

| Key | Action |
| --- | --- |
| `Super + H` | Show or hide the pill (`skyhand toggle`) |
| `Super + Shift + H` | Show the pill with the prompt open (`skyhand prompt`) |
| `Enter` | Send the prompt |
| `Shift + Enter` | New line |
| `Escape` | Close the drawer or the settings |

The two `Super` bindings live in `~/.config/hypr/bindings.lua`:

```lua
o.bind("SUPER + H", "Skyhand", { launch = "skyhand toggle" })
o.bind("SUPER + SHIFT + H", "Skyhand prompt", { launch = "skyhand prompt" })
```

## Command line

```
skyhand show | toggle | prompt | settings | hide | quit | --version
skyhand ask <prompt>     # give the agent a prompt, as if typed
skyhand stop             # stop the agent
skyhand demo
skyhand workspace new | focus agent-N | close agent-N
```

Only one copy runs. Later commands go to it over `$XDG_RUNTIME_DIR/skyhand.sock`,
so a keybinding returns at once. Every command except `hide`, `stop` and `quit`
starts Skyhand if it isn't running; workspace commands start it with the pill
hidden. Closing an agent workspace from the bar ends its agent desktop.

## Design

The look is Material 3 Expressive, light and cloudy: white-to-sky-blue bodies
with a soft blue glow, deep-blue ink, spring motion that overshoots a little,
and a slow bob, like a balloon. The shapes come from
[Dither](https://silaslunsford.me/dither-design/)'s expressive set, ported to
C++ in `src/shapes.cpp`. Only the approved ones are included: cookie 4, 6, 9
and 12, clover 4 and 8, square, triangle, hexagon and gem. Buttons morph
between them when they turn on (the mic goes from cookie 9 to clover 8 while
listening, and the text button from cookie 6 to square while the drawer is
open). There is no dither layer yet. The typeface is Google Sans Flex with its
roundness axis turned all the way up.

## Build

```
bin/build                                # cmake into build/
bin/test                                 # build, then run the tests offscreen
cmake --install build --prefix ~/.local  # put skyhand on PATH and in the launcher
bin/install-bar-widget                   # show agent workspaces on the Omarchy bar
bin/package                              # the Arch package, into dist/
```

## Releasing

Bump the version in `CMakeLists.txt` (the package takes it from there), commit,
and push a tag for it:

```
git tag v0.3.0 && git push origin v0.3.0
```

The release workflow builds the package in an Arch container, runs the tests,
and publishes a GitHub release with the package attached, which is where
installs and the updater get it. The updater reads releases from the
repository named by `SKYHAND_UPDATE_REPO` in `CMakeLists.txt`; it needs the
repository to be public.

Needs Qt 6 (base, declarative, wayland), `layer-shell-qt`, `wayland`
(`wayland-scanner`) and CMake. At run time: `grim` and `wtype`, `sway` for
agent desktops, and `codex` or `opencode`.
