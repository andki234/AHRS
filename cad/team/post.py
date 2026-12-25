# SPDX-License-Identifier: GPL-3.0-or-later
"""The team's message board: cad/team/BOARD.md. Messages are only added, never changed.

Write:  python cad/team/post.py FROM TO "message" [file ...]
        TO is a role or "all". Files are copied to cad/team/files/
Read:   python cad/team/post.py read [number of messages] [role]
        Newest last. With a role: only messages to that role or to all
"""
import os
import shutil
import sys
import time
from datetime import datetime
from pathlib import Path

HERE = Path(__file__).resolve().parent
BOARD, FILES, LOCK = HERE / "BOARD.md", HERE / "files", HERE / "board.lock"
MARK = "\n### "


def read(count, role):
    messages = BOARD.read_text(encoding="utf-8").split(MARK)[1:]
    if role:
        messages = [m for m in messages if f" → {role}\n" in m or " → all\n" in m]
    print(MARK.join(["", *messages[-count:]]).strip())


def post(sender, to, text, files):
    names = []
    for number in range(200):  # one writer at a time
        try:
            os.close(os.open(LOCK, os.O_CREAT | os.O_EXCL))
            break
        except (FileExistsError, PermissionError):
            if number == 199:
                sys.exit("board.lock is held by somebody: nothing posted")
            time.sleep(0.05)
    try:
        stamp = datetime.now()
        for file in map(Path, files):
            names.append(f"{stamp:%H%M%S}-{sender}-{file.name}")
            shutil.copyfile(file, FILES / names[-1])
        links = "".join(f"\n- [{name}](files/{name})" for name in names)
        with open(BOARD, "a", encoding="utf-8", newline="\n") as board:
            board.write(f"{MARK}{stamp:%H:%M:%S} {sender} → {to}\n\n{text.strip()}\n{links}\n")
    finally:
        LOCK.unlink()


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    args = sys.argv[1:]
    if args[:1] == ["read"]:
        read(int(args[1]) if len(args) > 1 else 20, args[2] if len(args) > 2 else None)
    elif len(args) >= 3:
        post(args[0], args[1], args[2], args[3:])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
