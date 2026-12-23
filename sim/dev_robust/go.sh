#!/bin/sh
# Judge (development seeds) and debug build; the summary only
cd "$(dirname "$0")/../.." || exit 1
PY=.venv/Scripts/python
$PY sim/hostcc.py sim/out/robust/dbg.exe sim/dev_robust/dbg.c sim/simflight.c -Wno-double-promotion || exit 1
$PY sim/run.py --only robust --jobs 6 "$@" > sim/out/robust/r.txt 2>&1
grep -E "robust +\|" sim/out/robust/r.txt | sed -n '/^ALL/q;p' | head -36
grep -E "^ALL" sim/out/robust/r.txt
grep -iE "error|warning" sim/out/robust/r.txt
