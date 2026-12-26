"""Exercise Position in the real terminal at 80x25 and 145x45; keep evidence in var/."""
from pathlib import Path
import shutil
import subprocess
import time

ROOT = Path(__file__).resolve().parents[1]
SERVER = "ep-position"


def tmux(*args):
    return subprocess.check_output(["tmux", "-L", SERVER, *args], cwd=ROOT, text=True)


def keys(*args):
    tmux("send-keys", "-t", "position", *args)
    time.sleep(0.3)


def capture(name):
    text = tmux("capture-pane", "-t", "position", "-p")
    (ROOT / "var" / name).write_text(text)
    return text


try:
    for width, height in [(80, 25), (145, 45)]:
        sample = ROOT / "var" / f"position-ui-{width}.doc"
        shutil.copy(ROOT / "var/samples/word55/LETTER.DOC", sample)
        preferences = ROOT / "var" / "position-preferences"
        preferences.mkdir(exist_ok=True)
        command = f"XDG_CONFIG_HOME={preferences} TERM=xterm-256color {ROOT}/build/ep {sample}"
        tmux("new-session", "-d", "-s", "position", "-x", str(width), "-y", str(height), command)
        time.sleep(0.5)
        keys("Escape", "o"); keys("o")
        assert "Format Position" in capture(f"position-form-{width}.txt")
        keys("-l", "Right"); keys("Tab", "Tab")
        keys("-l", "Top"); keys("Tab", "Tab")
        keys("-l", "3.81 cm"); keys("Tab")
        keys("-l", "0.125 in"); keys("Enter")
        assert "Format Position" not in capture(f"position-accepted-{width}.txt")
        keys("C-l"); capture(f"position-layout-{width}.txt")
        keys("C-z"); capture(f"position-undo-{width}.txt")
        keys("C-y"); keys("C-s")
        tmux("kill-session", "-t", "position")
        tmux("new-session", "-d", "-s", "position", "-x", str(width), "-y", str(height), command)
        time.sleep(0.5)
        keys("Escape", "o"); keys("o")
        text = capture(f"position-reopened-{width}.txt")
        assert "Right" in text and "Top" in text and '1.5"' in text and '0.125"' in text
        rows = text.splitlines()
        row = next(number for number, line in enumerate(rows) if "OK" in line and "Cancel" in line)
        column = rows[row].index("Cancel") + 2
        keys("-l", f"\x1b[<0;{column+1};{row+1}M")
        keys("-l", f"\x1b[<0;{column+1};{row+1}m")
        assert "Format Position" not in capture(f"position-cancel-{width}.txt")
        tmux("kill-session", "-t", "position")
finally:
    subprocess.run(["tmux", "-L", SERVER, "kill-server"], stderr=subprocess.DEVNULL)
print("Position terminal checks passed")
