# SPDX-License-Identifier: GPL-3.0-or-later
"""Check the air data board and make the files that JLCPCB needs.

Run: python cad/airdata/export.py   (needs KiCad 10; set KICAD_CLI if it is installed elsewhere)

Stops if the electrical check or the design check finds anything. Writes to cad/airdata/production/.
"""
import csv
import os
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
SCHEMATIC = HERE / "pcb" / "airdata.kicad_sch"
BOARD = HERE / "pcb" / "airdata.kicad_pcb"
OUT = HERE / "production"
CLI = os.environ.get("KICAD_CLI", r"C:\Program Files\KiCad\10.0\bin\kicad-cli.exe")
LAYERS = "F.Cu,In1.Cu,In2.Cu,B.Cu,F.Paste,B.Paste,F.Silkscreen,B.Silkscreen,F.Mask,B.Mask,Edge.Cuts"


def kicad(*args):
    """Run kicad-cli and stop the program if it fails."""
    command = [CLI, *map(str, args)]
    result = subprocess.run(command, check=False, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if result.returncode:
        sys.exit(f"kicad-cli {' '.join(map(str, args[:3]))} failed:\n{result.stdout}{result.stderr}")


def read_csv(path):
    with open(path, encoding="utf-8", newline="") as file:
        return list(csv.DictReader(file))


def write_csv(path, header, rows):
    with open(path, "w", encoding="utf-8", newline="") as file:
        writer = csv.writer(file, lineterminator="\n")
        writer.writerow(header)
        writer.writerows(rows)


def main():
    OUT.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory() as name:
        tmp = Path(name)
        kicad("sch", "erc", "--severity-all", "--exit-code-violations", "-o", tmp / "erc.rpt", SCHEMATIC)
        kicad("pcb", "drc", "--severity-all", "--schematic-parity", "--exit-code-violations",
              "-o", tmp / "drc.rpt", BOARD)

        gerbers = tmp / "gerbers"
        gerbers.mkdir()
        kicad("pcb", "export", "gerbers", "--layers", LAYERS, "--subtract-soldermask",
              "-o", f"{gerbers}{os.sep}", BOARD)
        kicad("pcb", "export", "drill", "--excellon-separate-th", "-o", f"{gerbers}{os.sep}", BOARD)
        with zipfile.ZipFile(OUT / "airdata-gerbers.zip", "w", zipfile.ZIP_DEFLATED) as archive:
            for file in sorted(gerbers.iterdir()):
                archive.write(file, file.name)

        kicad("sch", "export", "bom", "--fields", "Reference,Value,Footprint,LCSC,MPN", "--labels",
              "Reference,Value,Footprint,LCSC,MPN", "--group-by", "Value,Footprint,LCSC", "--ref-range-delimiter", "",
              "-o", tmp / "bom.csv", SCHEMATIC)
        parts = [row for row in read_csv(tmp / "bom.csv") if row["LCSC"]]     # the rest is fitted by hand
        write_csv(OUT / "airdata-bom.csv", ["Comment", "Designator", "Footprint", "LCSC Part #"],
                  [[row["MPN"], row["Reference"], row["Footprint"].split(":")[-1], row["LCSC"]] for row in parts])

        fitted = {ref for row in parts for ref in row["Reference"].replace(" ", "").split(",")}
        kicad("pcb", "export", "pos", "--format", "csv", "--units", "mm", "--side", "front",
              "-o", tmp / "pos.csv", BOARD)
        places = [row for row in read_csv(tmp / "pos.csv") if row["Ref"] in fitted]
        if {row["Ref"] for row in places} != fitted:
            sys.exit(f"no position for {sorted(fitted - {row['Ref'] for row in places})}")
        write_csv(OUT / "airdata-positions.csv", ["Designator", "Mid X", "Mid Y", "Layer", "Rotation"],
                  [[row["Ref"], row["PosX"], row["PosY"], "Top", row["Rot"]] for row in places])

    kicad("sch", "export", "pdf", "-o", OUT / "airdata-schematic.pdf", SCHEMATIC)
    kicad("pcb", "render", "--side", "top", "-w", "1300", "-h", "1150", "--background", "opaque",
          "-o", OUT / "board-top.png", BOARD)
    print(f"0 findings in both checks, {len(fitted)} parts for JLCPCB, files in {OUT}")


if __name__ == "__main__":
    main()
