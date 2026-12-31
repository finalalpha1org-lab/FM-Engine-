#!/usr/bin/env python3
"""Turn cargo / rustc / C++ (GCC, Clang, MSVC) / test failures in a build log into GitHub ::error:: annotations.

Annotations are readable through the checks API even when the raw job log is not.
Usage: annotate_log.py <log> [title]
"""
import re
import sys

path = sys.argv[1]
title = sys.argv[2] if len(sys.argv) > 2 else "build"
lines = open(path, errors="replace").read().splitlines()
ansi = re.compile(r"\x1b\[[0-9;]*m")
lines = [ansi.sub("", l) for l in lines]

blocks = []
i = 0
while i < len(lines):
    l = lines[i]
    if re.match(r"^(error(\[E\d+\])?:|thread '.*' panicked|.*panicked at |error: test failed|---- .* stdout ----|error: could not compile|.*: (fatal )?error: |.*: (fatal )?error [A-Z]+\d+:|.*error LNK\d+:|.*undefined reference to|collect2: error|.*ld: cannot find|FAIL\b)", l.strip()):
        block = [l.strip()]
        j = i + 1
        while j < len(lines) and len(block) < 14 and lines[j].strip() and not re.match(r"^(error|warning)(\[|:)", lines[j].strip()):
            block.append(lines[j].rstrip())
            j += 1
        blocks.append(" | ".join(block))
        i = j
    else:
        i += 1

if not blocks:
    blocks = [" | ".join(l for l in lines[-25:] if l.strip())]

# GitHub keeps 10 error annotations per step: pack the rest into the last one.
out = blocks[:9]
if len(blocks) > 9:
    out.append(" || ".join(blocks[9:]))
for b in out:
    print(f"::error title={title}::{b[:3800]}")
print(f"{len(blocks)} failure block(s) annotated", file=sys.stderr)
