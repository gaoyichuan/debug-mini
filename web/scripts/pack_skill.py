"""Build a standalone Debug Mini skill ZIP on stdout."""

import io
import sys
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

ROOT = Path(__file__).resolve().parents[2]
SKILL = ROOT / "skills/debug-mini"
TOOLS = ROOT / "firmware/tools"

# The bundle shares the same CLI and USB rules as the console.
FILES = {
    "SKILL.md": SKILL / "SKILL.md",
    "agents/openai.yaml": SKILL / "agents/openai.yaml",
    "scripts/inspect_probe.py": SKILL / "scripts/inspect_probe.py",
    "scripts/minictl.py": TOOLS / "minictl.py",
    "udev/70-debug-mini.rules": TOOLS / "70-debug-mini.rules",
    "udev/70-debug-mini-isp.rules": TOOLS / "70-debug-mini-isp.rules",
    "udev/71-debug-mini-serial.rules": TOOLS / "71-debug-mini-serial.rules",
    "LICENSES/MIT.txt": ROOT / "LICENSES/MIT.txt",
    "LICENSES/CC-BY-4.0.txt": ROOT / "LICENSES/CC-BY-4.0.txt",
}


def bundle():
    output = io.BytesIO()
    with ZipFile(output, "w") as archive:
        for name, path in FILES.items():
            entry = ZipInfo(f"debug-mini/{name}")
            entry.create_system = 3
            entry.external_attr = (0o100755 if name.endswith(".py") else 0o100644) << 16
            archive.writestr(entry, path.read_bytes(), compress_type=ZIP_DEFLATED)
    return output.getvalue()


if __name__ == "__main__":
    sys.stdout.buffer.write(bundle())
