<img src="assets/icon.svg" width="64" height="64" alt="">

# Skyhand

Computer use for Linux. Skyhand is a floating pill on the right edge of the
screen, above every window. Tell it what to do, by voice through your Omarchy
dictation app or typed into a cloud that drops out of it, and an agent does it:
Codex, OpenCode or Claude Code, driving the computer through Skyhand's tools while a fluffy
cursor of its own shows where it's pointing.

<img src="docs/screenshot.png" width="345" alt="Skyhand's pill with the prompt drawer open, light"> <img src="docs/screenshot-dark.png" width="345" alt="Skyhand's settings, on the Look page, dark">

## Testing Skyhand

Thanks for trying it. Skyhand is early, so expect rough edges, and tell us
about them.

### What you need

- Omarchy (or another Arch setup running Hyprland) on an x86_64 machine.
- Codex, OpenCode or Claude Code, signed in, with a model that can see images. Skyhand
  works from screenshots, so it refuses models that can't.

### 1. Install Skyhand

Run this in a terminal. It downloads the latest release and installs it with
pacman, which asks for your password and brings what Skyhand needs (`grim`,
`wtype`, `sway`, `layer-shell-qt`):

```
curl -fsSL https://raw.githubusercontent.com/Ember2819/cu-linux/master/install.sh | bash
```

Or do it by hand: download `skyhand-<version>-x86_64.pkg.tar.zst` from the
[latest release](https://github.com/Ember2819/cu-linux/releases/latest), then
run `sudo pacman -U skyhand-*.pkg.tar.zst`.

### 2. Install an agent and sign in

Skyhand doesn't come with a model. It drives an agent CLI you already have, on
your own account. Pick one:

```
sudo pacman -S openai-codex   # then run: codex login
sudo pacman -S opencode       # then run: opencode auth login
sudo pacman -S claude-code    # then run: claude, and log in
```

Sign in once in a terminal. Skyhand uses the same sign-in.

### 3. Open it

Open **Skyhand** from the app launcher. The pill shows on the right edge of the
screen, and the first time, the settings open with it:

- On the **Agent** page, pick Codex, OpenCode or Claude. Leave the model empty to use
  the CLI's default, or name one. The line under it says whether that model can
  see.
- On the **App** page, tap **Add a shortcut**. `Super + H` then shows and hides
  the pill, and `Super + Shift + H` opens it with the prompt ready. Turn on
  **Start Skyhand when I log in** if you want it there every time.

### 4. Try it

Tap the **T** on the pill (or press `Super + Shift + H`), type something like
"open the calculator and work out 42 + 13", and press Enter. The agent works on
an agent workspace of its own, shown in blue on the bar, so you can keep using
your computer. Tap the status line in the drawer to go watch. Say "on my
screen" in the prompt to have it use your screen instead. You can follow up
("now add 13 to that") and it remembers the conversation.

### Stay in control

The three chips above the prompt show where the next request will run.
**Workspace** uses the separate agent desktop. **My screen** lets the agent
operate the focused monitor. **Guide me** lets it look at that monitor and
point things out. In Guide mode Skyhand only exposes observation and highlight
tools and rejects input and app launches. Tap a selected override again to
return to automatic routing. Follow-ups normally stay on the same desktop.

Try “Where can I change the font size?” in Guide mode. A labeled ring marks
the control for 20 seconds without moving the pointer. Tap the × on the pill
to clear it early. Switch to My screen to ask Skyhand to make a change.

- **Correct a task** by typing or dictating an update and pressing Enter. The
  agent interrupts the old turn and checks the screen again. It resumes the
  CLI conversation when the backend has supplied a session ID.
- **Pause** in the drawer to take over. Opening the prompt or settings while
  Skyhand uses your screen also pauses it. Press Enter with an empty prompt
  or tap Play to continue. The foreground drawer closes during actions so
  the target stays visible.
- **Stop** from the pill or drawer to end the task. This cancels pending
  input and releases held pointer buttons. It can't undo completed actions
  or close apps the agent already launched.

### Updates

Skyhand checks for new releases once a day. When there is one, a dot shows on
the settings button. Open the **App** page and tap **Update and restart**. It
asks for your password, installs the new version and restarts. Turn the daily
check off on the same page if you'd rather check yourself.

Behind the scenes, it downloads the package, checks it against GitHub's
checksum, installs it with `pkexec pacman -U` (without a polkit agent, a
terminal opens to run `sudo` instead) and restarts Skyhand. A copy built from
source says there's an update but leaves installing it to you.

### Reporting a problem

[Open an issue](https://github.com/Ember2819/cu-linux/issues/new) with:

- what you asked it to do, and what happened instead;
- the version, from the **App** page or `skyhand --version`;
- if the agent misbehaved, `~/.local/state/skyhand/last-run.log`, which has the
  last prompt and the agent's output. Read it before you attach it, since it
  includes what you typed.

### Uninstalling

```
sudo pacman -R skyhand
rm -rf ~/.config/skyhand ~/.config/omarchy/plugins/skyhand.agents ~/.config/autostart/skyhand.desktop
```

If you added the shortcut, delete the two `Skyhand` lines from
`~/.config/hypr/bindings.lua`.

## The pill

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
- **Claude** runs as `claude -p --output-format stream-json`, with its built-in
  tools turned off (`--tools ""`) and only Skyhand's MCP server loaded
  (`--strict-mcp-config`). Skyhand's tools are pre-approved and everything else
  is denied (`--permission-mode dontAsk`), since headless it can't ask.

In action mode the agent gets thirteen tools through `skyhand mcp`, an MCP server the CLI
starts, which hands each call to the running Skyhand:

| Tool | What it does |
| --- | --- |
| `screenshot` | Looks at the screen |
| `zoom` | Inspects a 2× detail with full-screen ruler labels |
| `highlight` | Places a click-through marker and note on your screen |
| `wait` | Waits 100–5000 ms for a transition, then looks again |
| `move_mouse` | Moves the pointer to a point |
| `left_click`, `right_click`, `double_click` | Moves there and clicks |
| `scroll` | Scrolls the pane under a point vertically or horizontally |
| `key` | Sends one key or chord such as Escape, Ctrl+L or Ctrl+Shift+Z |
| `drag` | Presses at one point, moves to another, lets go |
| `type` | Types text (a newline presses Enter) |
| `launch_app` | Opens an app by its name in the launcher |

Coordinates are absolute pixels in the full screenshot, at most 1280 wide
and 1600 high. Rulers are spaced 100 pixels apart, or 50 in a zoomed view.
Codex and OpenCode get the initial image with the prompt. Skyhand deletes its
temporary attachment when the turn ends. CLI backends may retain their own
history. Input actions return a fresh screenshot so the agent can verify
the result. A change in the focused window on your screen blocks input
until the agent looks again. Repeated identical clicks, drags, app launches
and text entries are limited to two consecutive attempts.

**Only models that can see.** Skyhand works from screenshots, so it checks the
model in [models.dev](https://models.dev)'s catalog (cached for a day in
`~/.cache/skyhand/vision.json`) and refuses one that can't take images, or
that it can't find there. With no model picked it uses the CLI's own default.

**Conversations.** Follow-up prompts carry on the same conversation (`codex
exec resume`, `opencode run --session`, `claude --resume`), so "now add 13 to that" works. It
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

The agent is instructed to stop before buying things, sending messages,
deleting your things or entering passwords. These instructions depend on
the model. Keep an eye on sensitive tasks. The last run's prompt and
the CLI's output are in `~/.local/state/skyhand/last-run.log`.

## The agent's cursor

The agent gets a cursor of its own: a puffy white pointer, with the notch in
its short side, a blue glow and a "Skyhand" tag, drawn beside your real
pointer, never in place of it. It glides to each point rather than jumping,
leans into its turns, and ripples when it clicks. On your screen it lives on a
click-through layer over everything; on an agent desktop `skyhand cursor-host`
draws it there. `skyhand demo` sends it around the screen to look at.

## Settings

Four pages (Ctrl+Tab goes to the next), saved in
`~/.config/skyhand/settings.json`.

**Agent**

- **Agent**: Codex, OpenCode or Claude, with a note if it isn't installed or
  Codex or Claude isn't signed in.
- **Model**: empty for the CLI's default (from `~/.codex/config.toml`,
  Claude's `settings.json`, or OpenCode's config or the model it last used). OpenCode's are
  `provider/model`. A line underneath says whether it can see.
- **Works in**: its own workspace, or your screen.

**Actions**

- **Action speed** sets pointer travel time and the delay before Skyhand
  inspects the result. Choose Fast, Balanced (default) or Deliberate. The
  model and network have their own latency.
- **Custom instructions** add up to 1,000 characters of preferences to
  requests, for example “Use Firefox for browsing.” These are saved locally
  and sent to your selected backend. Keep sensitive information out.

**App**

- **Shortcut**: shows the key that brings the pill back, or adds one to
  `~/.config/hypr/bindings.lua` (`Super + H` and `Super + Shift + H`, or the
  next free keys), after backing the file up.
- **Start Skyhand when I log in**: an XDG autostart entry.
- **Updates**: the version, a check, and the update button.

**Look**

- **Appearance**: System, Light or Dark. System follows the Omarchy theme's
  light or dark (its `colors.toml` `mode`, a `light.mode` file, or a light
  background, as Omarchy decides it), live when you switch themes, and the
  desktop's colour scheme without Omarchy. Dither's other modes work too, set
  as `"appearance"` in `settings.json`: `soft` (light, low glare), `white` and
  `black` (dark on true black).
- **Palette**: one of Dither's six: Slate (the default), Graphite, Moss, Dune,
  Plum or Harbor.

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
| `Enter` | Send a prompt or correction, or resume when paused with an empty prompt |
| `Ctrl + D` | Toggle dictation in the prompt drawer |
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
skyhand guide <prompt>   # show me where, without input
skyhand pause | resume   # take over or continue the task
skyhand stop             # stop the agent
skyhand demo
skyhand workspace new | focus agent-N | close agent-N
```

Only one copy runs. Later commands go to it over `$XDG_RUNTIME_DIR/skyhand.sock`,
so a keybinding returns at once. Every command except `hide`, `pause`, `resume`, `stop` and `quit`
starts Skyhand if it isn't running; workspace commands start it with the pill
hidden. Closing an agent workspace from the bar ends its agent desktop.

## Design

Skyhand is built on [Dither](https://github.com/sifi11/dither-design), a
pixel-expressive design system: Material 3's expressive shapes and springs,
passed through an 8×8 Bayer matrix. Its tokens are vendored in
`share/dither/dither.tokens.json`, the single source of truth, and
`src/dither.cpp` brings them to Qt Quick; to update Dither, copy that file in.

- **Colour**: Dither's colour roles, in its six palettes and five modes, light
  and dark. Flat and quiet: the pill and the drawers are one surface with a
  1px hairline round the whole cloud, puffs and all, instead of a glow, and
  there's one accent, for what's active. Hovered controls take a flat tint of
  their content colour; nothing ripples.
- **The pixel layer**: wherever something would fade, it dithers. A drawer's
  contents develop cell by cell in the Bayer matrix's order as it opens, and
  the ripples round the mic and the text button dissolve the same way
  (`DitherFade.qml`: the threshold mask in `DitherMask`, and MultiEffect's
  mask threshold animated over it, so cells are whole device pixels).
- **Shapes**: Dither's expressive set, ported to C++ in `src/shapes.cpp`. Only
  the approved ones are included: cookie 4, 6, 9 and 12, clover 4 and 8,
  square, triangle, hexagon and gem. Buttons morph between them when they turn
  on (the mic goes from cookie 9 to clover 8 while listening, and the text
  button from cookie 6 to square while the drawer is open); chips square off
  a little when picked.
- **Motion**: Dither's named springs (snappy, gentle, sheet, bouncy, springy,
  press), turned from Compose's stiffness and damping ratio into
  SpringAnimation's (`DitherSpring.qml`), plus a slow bob, like a balloon.
- **Type**: Geist for words and Geist Mono for the upper-case labels over each
  group of settings, on Dither's type scale.

The agent's cursor keeps its own white pointer and blue glow in every theme,
so it reads over whatever window it points at.

## Build

```
bin/build                                # cmake into build/
bin/test                                 # build, then run the tests offscreen
python3 tests/wayland_smoke.py           # test input in a private headless Sway with a simulated CLI
cmake --install build --prefix ~/.local  # put skyhand on PATH and in the launcher
bin/install-bar-widget                   # show agent workspaces on the Omarchy bar
bin/package                              # the Arch package, into dist/
```

## Releasing

Bump the version in `CMakeLists.txt` (the package takes it from there), commit,
and push a tag for it:

```
git tag v0.4.0 && git push origin v0.4.0
```

The release workflow builds the package in an Arch container, runs the tests,
and publishes a GitHub release with the package attached, which is where
installs and the updater get it. The updater reads releases from the
repository named by `SKYHAND_UPDATE_REPO` in `CMakeLists.txt`; it needs the
repository to be public.

Needs Qt 6 (base, declarative, wayland), `layer-shell-qt`, `wayland`
(`wayland-scanner`) and CMake. At run time: `grim` and `wtype`, `sway` for
agent desktops, and `codex`, `opencode` or `claude`.
