# SPDX-License-Identifier: GPL-3.0-or-later
"""Check the air data hardware files and documents with one command.

Run: .venv/Scripts/python cad/check.py [--airdata FOLDER]

FOLDER is a copy of cad/airdata to check instead of the installed files; the documents are then left out.
Prints one line for each check and at most five faults below it. Exit code 1 if anything fails.
Works on a temporary copy: no project file is written. Needs KiCad 10 (KICAD_CLI: another path to kicad-cli).
A pass proves only what is listed here, not that the design is good.
"""
import argparse
import json
import math
import os
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

CAD = Path(__file__).resolve().parent
CLI = Path(os.environ.get("KICAD_CLI", r"C:\Program Files\KiCad\10.0\bin\kicad-cli.exe"))
MODELS = CLI.parent.parent / "share/kicad/3dmodels"

SCREW_DRILL = 2.0       # mm, a hole at least this wide takes a screw
SCREW_RING = 3.2        # mm radius: bare ring of 6.4 mm under the screw head, HARDWARE_DESIGN.md section 5
EDGE_MARGIN = 0.5       # mm from ring or via to the board's edge, as "edge" in airdata.kicad_dru
SHOWN = 5

# What the finished board must have. Without this an empty file would pass.
BLOCK = "Pressure_block"
BLOCK_MODELS = ["airdata_block.step"] + ["hose_nipple.step"] * 3
SCREW_HOLES = {"H5", "H6", "H7", "H8", "H9", "H10"}
LAYERS = "F.Cu,In1.Cu,In2.Cu,B.Cu,F.Paste,B.Paste,F.Silkscreen,B.Silkscreen,F.Mask,B.Mask,Edge.Cuts"  # as export.py

# Documents that describe the present revision, and words that no longer apply. History: write "retired" in the line.
CURRENT = ["HARDWARE_DESIGN.md", "MECHANICS.md", "JLCPCB_ORDERING.md", "README.md", "airdata/README.md",
           "airdata/block/ORDER_PROMPT.md", "HARDWARE_DESIGN.docx", "airdata/block/MECHANICAL_DESIGN.docx"]
RETIRED = r"air_core|PCB_TEAM_PROMPT|SAMPLING\.md|(?:project|electronics|software|team)-leader|post\.py"
REVISION = r"\brev(?:ision)?\.? ([A-Z](?:\.\d+)?)\b"


def parse(text):
    """KiCad's file format as nested lists of strings."""
    stack = [[]]
    for quoted, bracket, word in re.findall(r'"((?:[^"\\]|\\.)*)"|([()])|([^\s()"]+)', text):
        if bracket == "(":
            stack.append([])
        elif bracket == ")":
            done = stack.pop()
            stack[-1].append(done)
        else:
            stack[-1].append(word or quoted)
    return stack[0][0]


def every(node, name):
    return [item for item in node if isinstance(item, list) and item and item[0] == name]


def first(node, name):
    found = every(node, name)
    return found[0][1:] if found else []


def point(node, name):
    return tuple(float(value) for value in first(node, name)[:2])


def reference(part):
    return next((prop[2] for prop in every(part, "property") if prop[1] == "Reference"), "?")


def arc(start, mid, end, steps=64):
    """Points on the arc through three points."""
    (ax, ay), (bx, by), (cx, cy) = start, mid, end
    d = 2 * (ax * (by - cy) + bx * (cy - ay) + cx * (ay - by))
    a, b, c = ax * ax + ay * ay, bx * bx + by * by, cx * cx + cy * cy
    x = (a * (by - cy) + b * (cy - ay) + c * (ay - by)) / d
    y = (a * (cx - bx) + b * (ax - cx) + c * (bx - ax)) / d
    angles = [math.atan2(py - y, px - x) for px, py in (start, mid, end)]
    sweep = (angles[2] - angles[0]) % math.tau
    if (angles[1] - angles[0]) % math.tau > sweep:
        sweep -= math.tau
    r = math.hypot(ax - x, ay - y)
    return [(x + r * math.cos(angles[0] + sweep * i / steps), y + r * math.sin(angles[0] + sweep * i / steps))
            for i in range(steps + 1)]


def outline(board):
    """The board's edge as short lines, and the kinds of shapes that this program cannot read."""
    lines, unknown = [], []
    shapes = [item for item in board if isinstance(item, list) and item[0].startswith("gr_")]
    shapes += [item for part in every(board, "footprint") for item in part if isinstance(item, list)
               and item[0].startswith("fp_")]
    for shape in shapes:
        if first(shape, "layer") != ["Edge.Cuts"]:
            continue
        if shape[0] == "gr_line":
            points = [point(shape, "start"), point(shape, "end")]
        elif shape[0] == "gr_arc":
            points = arc(point(shape, "start"), point(shape, "mid"), point(shape, "end"))
        else:
            unknown.append(f"edge shape {shape[0]} is not supported: edge distances are not complete")
            continue
        lines += zip(points, points[1:], strict=False)
    return lines, unknown


def distance(p, line):
    (ax, ay), (bx, by) = line
    dx, dy = bx - ax, by - ay
    t = max(0, min(1, ((p[0] - ax) * dx + (p[1] - ay) * dy) / ((dx * dx + dy * dy) or 1)))
    return math.hypot(p[0] - ax - t * dx, p[1] - ay - t * dy)


def inside(p, lines):
    crossings = 0
    for (ax, ay), (bx, by) in lines:
        if (ay > p[1]) != (by > p[1]) and p[0] < ax + (p[1] - ay) * (bx - ax) / (by - ay):
            crossings += 1
    return crossings % 2 == 1


def holes(board):
    """Name, centre and the radius that must stay on the board, for each hole and via."""
    found = [("via", point(via, "at"), float(first(via, "size")[0]) / 2) for via in every(board, "via")]
    for part in every(board, "footprint"):
        x, y, *turn = map(float, first(part, "at"))
        angle = math.radians(turn[0] if turn else 0)
        for pad in every(part, "pad"):
            drill = [float(value) for value in first(pad, "drill") if re.fullmatch(r"[\d.]+", str(value))]
            if not drill:
                continue
            px, py = point(pad, "at")
            centre = (x + px * math.cos(angle) + py * math.sin(angle), y - px * math.sin(angle) + py * math.cos(angle))
            radius = max(map(float, first(pad, "size"))) / 2
            found.append((reference(part), centre, max(radius, SCREW_RING) if max(drill) >= SCREW_DRILL else radius))
    return found


def check_holes(board):
    lines, faults = outline(board)
    if not lines:
        return ["no board edge found"], ""
    least = math.inf
    found = holes(board)
    faults += [f"{name}: screw hole is missing" for name in sorted(SCREW_HOLES - {name for name, _, _ in found})]
    for name, centre, radius in found:
        gap = min(distance(centre, line) for line in lines) - radius
        if not inside(centre, lines):
            faults.append(f"{name} at {centre[0]:g}, {centre[1]:g} is outside the board")
        elif gap < EDGE_MARGIN:
            faults.append(f"{name} at {centre[0]:g}, {centre[1]:g}: ring of radius {radius:g} is {gap:.2f} mm from the "
                          f"edge, limit {EDGE_MARGIN}")
        least = min(least, gap)
    return faults, f"{len(found)} holes and vias, least {least:.2f} mm from ring to edge, limit {EDGE_MARGIN}"


def check_models(board, folder):
    faults, count = [], 0
    blocks = [part for part in every(board, "footprint") if part[1].split(":")[-1] == BLOCK]
    models = [Path(model[1]).name for part in blocks for model in every(part, "model")]
    if sorted(models) != sorted(BLOCK_MODELS):
        faults.append(f"the block must be on the board with {len(BLOCK_MODELS)} models, found: {models or 'nothing'}")
    for part in every(board, "footprint"):
        name, models = reference(part), every(part, "model")
        pads = every(part, "pad")
        if not models and not (pads and all(pad[2] == "np_thru_hole" for pad in pads)):
            faults.append(f"{name} has no 3D model")
        hiding = {"exclude_from_pos_files", "dnp"} & set(first(part, "attr"))
        if models and hiding:
            faults.append(f"{name} is hidden in KiCad's 3D view by {', '.join(sorted(hiding))}")
        for model in models:
            count += 1
            path = re.sub(r"\$\{KICAD\d+_3DMODEL_DIR\}", MODELS.as_posix(), model[1])
            path = path.replace("${KIPRJMOD}", (folder / "pcb").as_posix())
            if not Path(path).is_file():
                faults.append(f"{name}: model file is missing, {model[1]}")
            elif path.endswith(".step") and not Path(path).read_bytes().startswith(b"ISO-10303-21"):
                faults.append(f"{name}: not a STEP file, {model[1]}")
            if first(model, "hide") == ["yes"]:
                faults.append(f"{name}: model is hidden, {model[1]}")
    return faults, f"{count} models"


def kicad(kind, check, source, report, *options):
    """Run ERC or DRC and return the findings."""
    command = [CLI, kind, check, "--severity-all", "--format", "json", *options, "-o", report, source]
    result = subprocess.run(list(map(str, command)), check=False, capture_output=True, text=True, encoding="utf-8",
                            errors="replace")
    if result.returncode or not report.exists():
        return [f"kicad-cli failed: {(result.stderr or result.stdout).strip()[:200]}"]
    data = json.loads(report.read_text(encoding="utf-8"))
    found = [item for sheet in data.get("sheets", []) for item in sheet["violations"]]
    for name in ("violations", "unconnected_items", "schematic_parity"):
        found += data.get(name, [])
    return [f"{item['type']}: {item['description']}" for item in found]


def undated(data):
    """The lines of an order file without those that hold the time of the export."""
    return [line for line in data.decode("utf-8", "replace").splitlines()
            if not re.search(r"CreationDate|^G04 Created by|^; DRILL file", line)]


def check_order(board, folder, temp):
    """Compare the order files with a new export of the same board."""
    archive = folder / "production/airdata-gerbers.zip"
    if not archive.exists():
        return ["airdata-gerbers.zip is missing"], ""
    temp.mkdir()
    for options in (["gerbers", "--layers", LAYERS, "--subtract-soldermask"], ["drill", "--excellon-separate-th"]):
        command = [CLI, "pcb", "export", *options, "-o", f"{temp}{os.sep}", board]
        result = subprocess.run(list(map(str, command)), check=False, capture_output=True, text=True, encoding="utf-8",
                                errors="replace")
        if result.returncode:
            return [f"kicad-cli failed: {(result.stderr or result.stdout).strip()[:200]}"], ""
    new = {path.name: undated(path.read_bytes()) for path in temp.iterdir()}
    with zipfile.ZipFile(archive) as file:
        old = {name: undated(file.read(name)) for name in file.namelist()}
    faults = [f"{name}: missing in the zip" for name in sorted(new.keys() - old.keys())]
    faults += [f"{name}: does not belong to this board" for name in sorted(old.keys() - new.keys())]
    faults += [f"{name}: differs from the board, export again" for name in sorted(new.keys() & old.keys())
               if new[name] != old[name]]
    if not new:
        faults.append("the new export is empty")
    return faults, f"{len(old)} files compared with a new export"


def words(path):
    """The text of a Markdown or Word file."""
    if path.suffix != ".docx":
        return path.read_text(encoding="utf-8")
    with zipfile.ZipFile(path) as archive:
        xml = archive.read("word/document.xml").decode("utf-8")
    return re.sub(r"<[^>]+>", "", xml.replace("</w:p>", "\n"))


def check_revision(board, schematic, folder, documents):
    wanted = first(first_node(schematic, "title_block"), "rev")[0]
    seen = {"board title": first(first_node(board, "title_block"), "rev")[0]}
    for text in every(board, "gr_text"):
        for revision in re.findall(REVISION, text[1]):
            seen[f"board text '{text[1][:40]}'"] = revision
    gerbers = folder / "production/airdata-gerbers.zip"
    if gerbers.exists():
        with zipfile.ZipFile(gerbers) as archive:
            for name in archive.namelist():
                project = re.search(r"\.ProjectId,[^*]*,([^,*]+)\*", archive.read(name).decode("utf-8", "replace"))
                if project:
                    seen[f"order file {name}"] = project[1]
    else:
        seen["order files"] = "missing"
    faults = [f"{place}: {revision}" for place, revision in seen.items() if revision != wanted]
    for path in documents:
        found = re.findall(REVISION, words(path))
        if wanted not in found:
            faults.append(f"{path.relative_to(CAD).as_posix()} never names it, but: {', '.join(sorted(set(found)))}")
    return faults, f"{wanted} in the schematic, {len(seen)} other places, {len(documents)} documents"


def first_node(node, name):
    return every(node, name)[0]


def check_words():
    faults = []
    files = [path for path in sorted(CAD.rglob("*.md"))
             if not {"files", "documents"} & set(path.relative_to(CAD).parts) and path.name != "BOARD.md"]
    for path in files:
        for number, line in enumerate(words(path).splitlines(), 1):
            hit = re.search(RETIRED, line)
            if hit and "retired" not in line.lower():
                faults.append(f"{path.relative_to(CAD).as_posix()}:{number}: {hit[0]}")
    return faults, f"{len(files)} documents"


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    options = argparse.ArgumentParser(description="Check the air data hardware files and documents")
    options.add_argument("--airdata", type=Path, help="a copy of cad/airdata to check instead")
    copy = options.parse_args().airdata
    source = (copy or CAD / "airdata").resolve()

    if list((source / "pcb").glob("~*.lck")):
        print("NOTE  KiCad has the files open: saved files are checked, what is on the screen may differ")
    failed = 0

    def show(name, faults, facts=""):
        nonlocal failed
        failed += bool(faults)
        print(f"{'FAIL' if faults else 'pass'}  {name}: {f'{len(faults)} faults. ' if faults else ''}{facts}")
        for fault in faults[:SHOWN]:
            print(f"        {fault}")
        if len(faults) > SHOWN:
            print(f"        and {len(faults) - SHOWN} more")

    if not CLI.is_file():
        print(f"FAIL  kicad-cli is not found: {CLI}")
        return 1
    with tempfile.TemporaryDirectory() as name:
        work = Path(name) / "airdata"           # KiCad may write settings beside the board, so it gets a copy
        shutil.copytree(source, work, ignore=shutil.ignore_patterns("~*", ".~*", "print"))
        schematic, board = work / "pcb/airdata.kicad_sch", work / "pcb/airdata.kicad_pcb"
        show("ERC", kicad("sch", "erc", schematic, Path(name) / "erc.json"), "all severities")
        show("DRC, unconnected, parity", kicad("pcb", "drc", board, Path(name) / "drc.json", "--schematic-parity"),
             "all severities")
        parsed = parse(board.read_text(encoding="utf-8"))
        show("holes to the edge", *check_holes(parsed))
        show("3D models", *check_models(parsed, work))
        show("order files", *check_order(board, work, Path(name) / "export"))
        documents = [] if copy else [CAD / item for item in CURRENT]
        show("revision", *check_revision(parsed, parse(schematic.read_text(encoding="utf-8")), work, documents))
    if not copy:
        show("retired words", *check_words())
    print(f"RESULT: {failed} failed" if failed else "RESULT: all passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
