"""Package XIP builds and stage published firmware for GitHub Pages."""

import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "firmware/tools"))
from minictl import PRODUCT, load_update

TAG = re.compile(r"v(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)")


def package():
    output = ROOT / "firmware/build/flash_xip/output"
    _, version = load_update(str(output / "demo.bin"), None)
    tag = "v" + version.removesuffix("-isp")
    if not TAG.fullmatch(tag):
        raise ValueError(f"Invalid firmware version: {version}")
    if os.environ.get("GITHUB_REF_TYPE") == "tag" and os.environ["GITHUB_REF_NAME"] != tag:
        raise ValueError(f"Image {version} requires tag {tag}")

    dest = ROOT / "firmware/build/release"
    dest.mkdir()
    checksums = []
    for ext in ("bin", "elf", "map"):
        file = dest / f"debug-mini-{tag}.{ext}"
        shutil.copyfile(output / f"demo.{ext}", file)
        checksums.append(f"{hashlib.sha256(file.read_bytes()).hexdigest()}  {file.name}\n")
    (dest / "SHA256SUMS").write_text("".join(checksums))
    print(f"Packaged {version}")


def stable_release(pages):
    versions = {}
    for page in pages:
        for release in page:
            match = TAG.fullmatch(release["tag_name"])
            if (
                match
                and release["published_at"]
                and not release["draft"]
                and not release["prerelease"]
            ):
                versions[tuple(map(int, match.groups()))] = release
    return versions[max(versions)] if versions else None


def stage():
    dest = ROOT / "web/dist/firmware"
    if dest.exists():
        shutil.rmtree(dest)
    api = f"repos/{os.environ['GITHUB_REPOSITORY']}/releases"
    pages = json.loads(subprocess.check_output(["gh", "api", api, "--paginate", "--slurp"]))
    release = stable_release(pages)
    if release is None:
        print("No stable firmware release yet. Publishing the console with local updates only.")
        return

    tag = release["tag_name"]
    filename = f"debug-mini-{tag}.bin"
    assets = {a["name"]: a["id"] for a in release["assets"] if a["state"] == "uploaded"}

    def download(name):
        if name not in assets:
            raise ValueError(f"Missing release asset {tag}/{name}")
        url = f"{api}/assets/{assets[name]}"
        return subprocess.check_output(["gh", "api", url, "-H", "Accept: application/octet-stream"])

    image = download(filename)
    digest = hashlib.sha256(image).hexdigest()
    if f"{digest}  {filename}" not in download("SHA256SUMS").decode().splitlines():
        raise ValueError(f"Checksum mismatch for {filename}")
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / filename
        path.write_bytes(image)
        _, version = load_update(str(path), None)
    if version != f"{tag[1:]}-isp":
        raise ValueError(f"Firmware {version} does not match {tag}")

    notes = release["body"] or release["name"] or tag
    manifest = {
        "product": PRODUCT,
        "version": version,
        "file": filename,
        "size": len(image),
        "sha256": digest,
        "changelog": notes,
        "changelogEn": notes,
    }
    dest.mkdir()
    (dest / filename).write_bytes(image)
    (dest / "latest.json").write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n")
    print(f"Staged {tag} from release {release['html_url']}")


if __name__ == "__main__":
    {"package": package, "stage": stage}[sys.argv[1]]()
