"""Drive the actual header/footer form with keys and SGR mouse at both supported sizes."""
from pathlib import Path
import shutil
import subprocess
import time

ROOT = Path(__file__).resolve().parents[1]
SERVER = "ep-format"


def tmux(*arguments):
    """Keep all sessions private and return captured text for assertions."""
    return subprocess.check_output(["tmux", "-L", SERVER, *arguments], cwd=ROOT, text=True)


def keys(*arguments):
    """Allow the editor to finish one input batch before inspecting its screen."""
    tmux("send-keys", "-t", "header", *arguments)
    time.sleep(1)


def capture(name):
    """Save a reviewable terminal capture inside this working copy."""
    text = tmux("capture-pane", "-t", "header", "-p")
    (ROOT / "var" / name).write_text(text)
    return text


try:
    subprocess.run(["tmux", "-L", SERVER, "kill-server"], stderr=subprocess.DEVNULL)
    for width, height in [(80, 25), (145, 45)]:
        sample = ROOT / "var" / f"header-ui-{width}.doc"
        shutil.copy(ROOT / "var/samples/word55/LETTER.DOC", sample)
        tmux("new-session", "-d", "-s", "header", "-x", str(width), "-y", str(height),
             f"TERM=xterm-256color {ROOT}/build/ep {sample}")
        time.sleep(1)
        keys("Escape", "o"); keys("h")
        assert "Format Header/Footer" in capture(f"header-form-{width}.txt")
        keys("Down", "Down", "Down", "Enter")
        # Choosing Footer suggests all pages. Move to its edge distance and type centimeters.
        keys("Tab", "Tab", "Tab", "Tab")
        keys("-l", "1.27 cm")
        keys("Enter")
        assert "Format Header/Footer" not in capture(f"header-accepted-{width}.txt")
        keys("C-l")
        capture(f"header-layout-{width}.txt")
        keys("C-z"); keys("C-y"); keys("C-s")
        # Restart from the saved Word file, then check its actual stored settings.
        tmux("kill-session", "-t", "header")
        tmux("new-session", "-d", "-s", "header", "-x", str(width), "-y", str(height),
             f"TERM=xterm-256color {ROOT}/build/ep {sample}")
        time.sleep(1)
        # Reopen the form and click Cancel using the terminal's SGR mouse protocol.
        keys("Escape", "o"); keys("h")
        text = capture(f"header-reopened-{width}.txt")
        assert '0.5"' in text and "Paragraph                  Footer" in text
        rows = text.splitlines()
        cancel_row = next(number for number, row in enumerate(rows) if "Cancel" in row and "OK" in row)
        cancel_column = rows[cancel_row].index("Cancel") + 2
        keys("-l", f"\x1b[<0;{cancel_column + 1};{cancel_row + 1}M")
        keys("-l", f"\x1b[<0;{cancel_column + 1};{cancel_row + 1}m")
        assert "Format Header/Footer" not in capture(f"header-cancel-{width}.txt")
        tmux("kill-session", "-t", "header")
finally:
    subprocess.run(["tmux", "-L", SERVER, "kill-server"], stderr=subprocess.DEVNULL)
print("Header/Footer terminal checks passed")
