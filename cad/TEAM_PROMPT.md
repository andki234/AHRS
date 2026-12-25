# How the agents work

2026-12-25, rebuilt after a review of the first night. The old text (sixteen retired roles, phases, the first layout's rules) is in git:
`git show eb81678:cad/TEAM_PROMPT.md`. Where the work stands: [team/HANDOVER.md](team/HANDOVER.md).
Decisions: [team/STATUS.md](team/STATUS.md). Picture: [team/TEAM.pdf](team/TEAM.pdf).

## Who does what

**The main session leads.** It plans, talks to the customer, does small jobs itself, starts agents, uses COM12 and KiCad, and alone commits.
A small job is one to three files with a known solution. For anything larger it hands out **one piece at a time**.

| Agent, in `.claude/agents/` | Job | Changes files |
|---|---|---|
| `developer` | Firmware, tests, PC display, Android | Those named in the task |
| `hardware` | Schematic, board, block, drawings, order files | Those named in the task |
| `reviewer` | Checks against requirement, data sheet and use | None |
| `fact-finder` | One question: data sheets, web, makers' limits | None |

- **Normally one agent at a time, at most two.** Two only for work that does not share files.
- One task for each agent, then it is finished. Continue it only for corrections within a few minutes. After a longer pause a new agent
  with the findings is cheaper than an old one with a long memory.
- Agents start no agents and do not write to each other. The message board (`team/BOARD.md`, `post.py`) is retired; it is only history.
- Start a new main session for each larger piece of work, from HANDOVER.md.

## Task in, at most 40 lines

```
Goal:          one sentence, and the requirement numbers (REQUIREMENTS.md) or the customer's words
Use:           mounted where, which way up, who touches it (only for hardware and screens)
May change:    files
Read:          files with section or lines
Done when:     command and expected result
Limits:        what must not change, what not to do
```

For `reviewer`: requirement, files, sources. **Not** why the builder chose the solution, and not the builder's report.

## Report out, at most 300 words

1. Requirement numbers: met or not, and the proof.
2. Command and output, run on the **installed** files, not on a copy.
3. A picture in the position of use, for everything that can be seen.
4. Assumptions, apart from facts.
5. Files changed, and what was not checked.

Details go into the document that owns the subject, not into the report. One fact stands in one document; others link to it.

## The order of work

1. **Requirement**, with the use: how is it mounted, made, handled? Unclear: ask the customer first.
2. **Build one small piece.** Test it.
3. **Review** by a new `reviewer`. Must findings are corrected and checked again.
4. **Commit.** Write three lines in HANDOVER.md. Then the next piece.

**Usage limit:** nothing new is started while a piece is unreviewed or uncommitted. Then a stop never leaves more than one piece half done.

Hardware has three gates. Rules for a new layout: [HARDWARE_DESIGN.md](HARDWARE_DESIGN.md), section 9.

| Gate | Passed when |
|---|---|
| Schematic frozen | ERC 0, each supply pin compared with its data sheet, parts can be bought, no OPEN question that changes it |
| Board and block ready | `cad/check.py` passes, reviewer says yes, and the customer has seen a picture in the position of use and **answered**: which way up, can the text be read, where does water go |
| Ready to order | Order files exported from exactly the reviewed board. **Only the customer orders** |

## Ask the customer

Ask **before** the work, one short question with advice, when:

- a requirement is missing, unclear or in conflict with another
- a part, dimension, connector, the look or the way of use changes, or a data sheet's advice is left out
- it costs money, deletes or publishes something, or touches the attitude filter or the aircraft

**An answer is recorded with the customer's own words and date** in STATUS.md as DECIDED. Silence, advice or an agent's yes is ASSUMED. Work may go on
with an assumption only if it is easy to change later.

## Rules that never bend

- **Without an air data board the software works exactly as before**, and does not use air data. Proof:
  [team/SOFTWARE_BREAKDOWN.md](team/SOFTWARE_BREAKDOWN.md), section 5.
- A fault on the air data board or its cable never stops the attitude. Old values are never shown as new.
- No air data into the attitude filter without the customer's yes.
- Nothing is deleted, pushed or ordered without the customer's yes. `CLAUDE.md` applies in full.
- KiCad is closed (no `~*.lck`) before board files change.
- Say what was measured, calculated or only believed. A passed rule check proves only its own rules.
