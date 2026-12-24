# Schematic rules

How schematics in this project are drawn. Example: [airdata.kicad_sch](airdata/pcb/airdata.kicad_sch)
([PDF](airdata/production/airdata-schematic.pdf)).

**Main rule: a reader can follow every signal with a finger, from connector to chip, without searching for names.**

## Connections

- Join parts with **wires**, as far as possible without making the drawing strange.
- Use **symbols for power nets only**: `GND`, `+3V3`, `VCC` and so on. Do not draw long power or ground wires across the
  sheet.
- A supply that exists in one place only, such as a filtered sensor supply, is drawn as a wire.
- Do not join parts by net label alone. Exception: a wire that would cross much of the drawing or go around several
  parts. Then use the same label at both ends, and only there.
- **Name important nets with a label on the wire**, even when the wire is complete. The board uses these names, so do
  not rename a net without updating the board.

## Layout

- Signals go from **left to right**: connector, protection, processing, sensors or outputs.
- Supply voltage points up, ground points down.
- The supply chain has its own row: input, filter, regulator, output.
- Repeated circuits look the same and are placed in a column with the same spacing.
- Place decoupling capacitors, pull-ups and series resistors next to the pin or line they belong to.
- Leave space between groups. Give each group a short heading. No boxes that wires must cross.

## Wires

- Only horizontal and vertical wires, on the 1.27 mm grid.
- As few crossings and bends as possible. Move or mirror a part before accepting a crossing.
- Lines that belong together, such as SCL and SDA, run side by side in the same order everywhere.
- A dot where three or more wires meet. No dot where wires only cross. Avoid four wires in one point.
- No wire through a part or a text.

## Symbols and text

- In our own symbols, order the pins so that the wires run straight: supply at the top, inputs on the left, outputs on
  the right. **Pin numbers always follow the data sheet.** Do not change symbols from KiCad's library.
- Every part shows its reference and value. No text on top of a symbol, a wire or another text.
- Parts that JLCPCB fits have the fields `LCSC` and `MPN`.
- Mark unused pins with a no-connect cross, unless the data sheet asks for something else.
- Put a `PWR_FLAG` on nets that get their power through a connector or a passive part.
- All text is in English. The title block has title, date, revision, licence and "Not a primary flight reference".

## Check before commit

1. ERC: 0 findings.
2. DRC with the schematic compared to the board: 0 findings, 0 unconnected.
3. After a change of the drawing only: export the netlist before and after. Nets and parts must be the same.
4. Look at the whole sheet as a picture: text that collides and strange detours are not found by ERC.
5. Update the PDF. For the air data board, `python cad/airdata/export.py` runs checks 1 and 2 and makes the PDF.
