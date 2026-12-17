#!/usr/bin/env python3
"""Exercise real Wayland input in a disposable headless Sway, without an AI account."""

import json
from pathlib import Path
import subprocess
import sys
import tempfile
import time

APP = Path(__file__).resolve().parents[1] / "build/skyhand"


def wait_for(test, seconds=10):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if test():
            return
        time.sleep(0.05)
    raise TimeoutError("Timed out waiting for " + str(test))


def fake_codex():
    home = Path.home()
    prompt = sys.stdin.read()
    frame = Path(next(arg.split("=", 1)[1] for arg in sys.argv if arg.startswith("--image=")))
    assert frame.read_bytes().startswith(b"\xff\xd8")
    assert not (frame.stat().st_mode & 0o077)
    args = json.loads(next(arg.split("=", 1)[1] for arg in sys.argv if arg.startswith("mcp_servers.skyhand.args=")))
    print('{"type":"thread.started","thread_id":"test-thread"}', flush=True)
    with subprocess.Popen([APP, *args], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as mcp:
        def call(name, /, error=False, **arguments):
            request = dict(id=1, jsonrpc="2.0", method="tools/call", params=dict(name=name, arguments=arguments))
            started = time.monotonic()
            print(json.dumps(request), file=mcp.stdin, flush=True)
            result = json.loads(mcp.stdout.readline())["result"]
            assert result["isError"] == error, (name, result["content"][0])
            if not error and name != "highlight":
                assert result["content"][1]["mimeType"] == "image/jpeg"
            with (home / "calls").open("a") as log:
                print(name, round((time.monotonic() - started) * 1000), "ms", file=log)
            return result["content"][0]["text"]

        if "GUIDE ONLY" in prompt:
            assert "Guide mode" in call("left_click", x=200, y=180, error=True)
            assert "Guide mode" in call("type", text="should never appear", error=True)
            assert "Guide mode" in call("launch_app", name="Calculator", error=True)
            call("highlight", x=200, y=100, label="Next step")
            (home / "guided").touch()
        elif "Updated user instruction" in prompt:
            assert "resume" in sys.argv and "test-thread" in sys.argv
            assert prompt.endswith("change the plan") and "keep working" in prompt
            call("highlight", x=200, y=100, label="Next step")
            (home / "steered").touch()
        elif "keep working" in prompt:
            (home / "waiting").touch()
            call("wait", ms=5000)
            raise AssertionError("Pause did not interrupt wait")
        else:
            call("zoom", x=155, y=110)
            call("left_click", x=200, y=180)
            call("type", text="alpha\nbeta", enter=True)
            call("key", key="Ctrl+L")
            call("double_click", x=330, y=220)
            call("scroll", x=330, y=220, steps=3)
            call("scroll", x=330, y=220, steps=-2, horizontal=True)
            call("key", key="not-a-key", error=True)
            call("left_click", x=1280, y=0, error=True)
            (home / "focus-changed").touch()
            assert "Focus changed" in call("left_click", x=200, y=180, error=True)
            (home / "focus-changed").unlink()
            call("screenshot")
            (home / "focus-changed").touch()
            assert "Focus changed" in call("type", text="should never appear", error=True)
            (home / "focus-changed").unlink()
            call("screenshot")
            call("left_click", x=400, y=200)
            call("left_click", x=400, y=200)
            call("left_click", x=400, y=200, error=True)
        mcp.stdin.close()
    # A valid JSON event need not have a trailing newline.
    print('{"type":"item.completed","item":{"type":"agent_message","text":"Finished."}}', end="")


def smoke(home):
    # No host sockets, session bus, model CLI, existing settings or display.
    env = dict(HOME=str(home), XDG_RUNTIME_DIR=str(home), XDG_CONFIG_HOME=str(home / "config"),
               XDG_STATE_HOME=str(home / "state"), XDG_CACHE_HOME=str(home / "cache"),
               PATH=f"{home}:/usr/bin", WLR_BACKENDS="headless", WLR_RENDERER="pixman",
               QT_QPA_PLATFORM="wayland", QT_QUICK_BACKEND="software", QT_FORCE_STDERR_LOGGING="1", LANG="C.UTF-8")
    for directory in ("config/skyhand", "cache/skyhand", "state/skyhand"):
        (home / directory).mkdir(parents=True)
    (home / "config/skyhand/settings.json").write_text('{"workplace":"screen","checkUpdates":false}')
    (home / "cache/skyhand/vision.json").write_text('{"openai/test":true}')
    (home / "sway.conf").write_text("default_border none\noutput HEADLESS-1 mode 1600x900\n")
    (home / "hyprctl").write_text("""#!/bin/sh
case "$1" in
monitors) echo '[{"focused":true,"name":"HEADLESS-1","width":1600,"height":900}]';;
activewindow) if test -f "$HOME/focus-changed"; then echo '{"address":"other"}'; else echo '{"address":"target"}'; fi;;
*) echo '[]';;
esac
""")
    (home / "codex").write_text(f'#!/bin/sh\nexec /usr/bin/python "{Path(__file__).resolve()}" --fake "$@"\n')
    (home / "notify-send").write_text('#!/bin/sh\necho "$*" >> "$HOME/notifications"\n')
    for executable in ("hyprctl", "codex", "notify-send"):
        (home / executable).chmod(0o700)
    (home / "target.qml").write_text("""
import QtQuick
Window {
    visible: true
    width: 1600; height: 900
    TextEdit {
        id: field
        anchors.fill: parent
        focus: true
        onTextChanged: console.warn("EDIT", JSON.stringify(text))
        Keys.onPressed: e => { if (e.key === Qt.Key_L && e.modifiers & Qt.ControlModifier) console.warn("CTRL-L") }
    }
    MouseArea {
        anchors.fill: parent
        onClicked: e => console.warn("CLICK", e.x, e.y)
        onDoubleClicked: e => console.warn("DOUBLE", e.x, e.y)
        onWheel: e => console.warn("WHEEL", e.angleDelta.x, e.angleDelta.y)
    }
}
""")
    children = []

    def start(*args):
        process = subprocess.Popen(args, env=env, stdout=log, stderr=log)
        children.append(process)
        return process

    def command(*args):
        subprocess.run([APP, *args], env=env, check=True, timeout=3)

    def notified(count):
        path = home / "notifications"
        return path.exists() and len(path.read_text().splitlines()) >= count

    with (home / "output").open("w") as log:
        try:
            start("sway", "-c", home / "sway.conf")
            wait_for(lambda: any(home.glob("wayland-[0-9]")))
            env["WAYLAND_DISPLAY"] = next(home.glob("wayland-[0-9]")).name
            start("qml6", home / "target.qml")
            time.sleep(0.75)
            start(APP, "ask", "exercise input")
            wait_for(lambda: notified(1), 20)
            events = (home / "output").read_text()
            print((home / "calls").read_text())
            assert "Finished." in (home / "notifications").read_text()
            for event in ["CLICK 250 225", "DOUBLE 413", "CTRL-L", "WHEEL 0 -360", "WHEEL 240 0",
                          r'EDIT "alpha\nbeta\n"']:
                assert event in events, event
            assert "should never appear" not in events
            command("ask", "keep working")
            wait_for(lambda: (home / "waiting").exists())
            time.sleep(0.15)
            command("pause")
            wait_for(lambda: not list((home / "skyhand").glob("frame-*.jpg")))
            command("ask", "change the plan")
            wait_for(lambda: notified(2))
            assert (home / "steered").exists()
            assert not list((home / "skyhand").glob("frame-*.jpg"))
            before = (home / "output").read_text().count("qml: CLICK")
            command("guide", "show me where")
            wait_for(lambda: notified(3))
            assert (home / "guided").exists()
            assert (home / "output").read_text().count("qml: CLICK") == before
            assert "should never appear" not in (home / "output").read_text()
            command("quit")
            assert children[-1].wait(timeout=3) == 0
            print("Wayland input, focus guard, frame cleanup, pause, steering and guide mode passed.")
        except Exception:
            for name in ("output", "notifications", "state/skyhand/last-run.log"):
                if (home / name).exists():
                    print((home / name).read_text()[-4000:], file=sys.stderr)
            raise
        finally:
            for process in reversed(children):
                if process.poll() is None:
                    process.terminate()
                    process.wait(timeout=5)


if __name__ == "__main__":
    if "--fake" in sys.argv:
        fake_codex()
    else:
        with tempfile.TemporaryDirectory(prefix="skyhand-test-") as directory:
            smoke(Path(directory))
