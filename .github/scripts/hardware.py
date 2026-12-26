"""Check the exported assembly data and package the board release."""

import csv
import hashlib
import io
import os
import re
import shutil
import zipfile
from pathlib import Path

CORE = Path(__file__).resolve().parents[2] / "boards/core"
BUILD = CORE / "build"
BOARD = "debug_mini_core"


def check_assembly(archive):
    def rows(name):
        return csv.DictReader(io.StringIO(archive.read(f"assembly/{name}.csv").decode("utf-8-sig")))

    refs = []
    for row in rows("bom"):
        group = [r.strip() for r in row["Reference"].split(",")]
        if len(group) != int(row["Quantity"]) or not row["MPN"].strip():
            raise ValueError(f"Check quantity and MPN for {group}")
        refs.extend(group)
    placed = [row["Ref"] for row in rows("positions")]
    if not refs or "" in refs or len(set(refs)) != len(refs) or sorted(refs) != sorted(placed):
        raise ValueError("Expected one placement per populated BOM reference")
    print(f"Matched {len(refs)} BOM references and placements")


def main():
    pcb = (CORE / f"{BOARD}.kicad_pcb").read_text()
    match = re.search(r'^\s*\(rev "(Rev[0-9]+)"\)', pcb, re.MULTILINE)
    if not match:
        raise ValueError("Expected a PCB title block revision such as Rev2651")
    revision = match[1]
    tag = f"pcb-{revision.lower()}"
    if os.environ.get("GITHUB_REF_TYPE") == "tag" and os.environ["GITHUB_REF_NAME"] != tag:
        raise ValueError(f"PCB revision {revision} requires tag {tag}")

    with zipfile.ZipFile(BUILD / f"{BOARD}_production.zip") as archive:
        for suffix in (
            "F_Cu.gtl",
            "In1_Cu.g1",
            "In2_Cu.g2",
            "B_Cu.gbl",
            "Edge_Cuts.gm1",
            "F_Mask.gts",
            "B_Mask.gbs",
            "F_Paste.gtp",
            "B_Paste.gbp",
            "F_Silkscreen.gto",
            "B_Silkscreen.gbo",
            "PTH.drl",
            "NPTH.drl",
        ):
            if not archive.read(f"fabrication/{BOARD}-{suffix}"):
                raise ValueError(f"Empty fabrication file: {suffix}")
        check_assembly(archive)

    dest = BUILD / "release"
    dest.mkdir()
    checksums = []
    for source, suffix in (
        ("_production.zip", "-production.zip"),
        ("_pcb.pdf", "-pcb.pdf"),
        ("_sch.pdf", "-schematic.pdf"),
        (".step", ".step"),
    ):
        file = dest / f"debug-mini-{revision}{suffix}"
        shutil.copyfile(BUILD / f"{BOARD}{source}", file)
        checksums.append(f"{hashlib.sha256(file.read_bytes()).hexdigest()}  {file.name}\n")
    (dest / "SHA256SUMS").write_text("".join(checksums))


if __name__ == "__main__":
    main()
