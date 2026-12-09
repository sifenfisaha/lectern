#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Regenerates the text module's fixture PDFs. Needs chromium and python3.
#   prose.pdf  one A5 page: a heading, abbreviations and decimals, and two hand-made line-break hyphens.
#   dense.pdf  one A4 page of three columns with about 1000 words; paragraph n starts with "Paranm".
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

python3 -I - "$work/dense.html" <<'PY'
import random, sys
words = ("reader page margin note memory recall interval attention column glyph ink paper "
         "sentence chapter figure index theory practice pattern signal habit session focus "
         "speed measure review answer question card link graph outline heading source method").split()
rng = random.Random(3)
paras = []
for n in range(1, 41):
    body = " ".join(rng.choice(words) for _ in range(25))
    paras.append(f"<p>Para{n:02d} {body}.</p>")
css = ("@page { size: A4; margin: 12mm; } body { font-family: 'Liberation Serif', serif; font-size: 8pt; "
       "line-height: 1.25; } .cols { column-count: 3; column-gap: 6mm; text-align: justify; } p { margin: 0 0 2mm; }")
html = (f"<!doctype html><html><head><meta charset='utf-8'><title>Dense Sample</title><style>{css}</style>"
        f"</head><body><div class='cols'>{''.join(paras)}</div></body></html>")
open(sys.argv[1], "w").write(html)
PY
cp "$here/prose.html" "$work/prose.html"

for name in prose dense; do
	# A private HOME keeps chromium's profile and caches out of the user's home directory.
	HOME="$work" XDG_CONFIG_HOME="$work" XDG_CACHE_HOME="$work" \
		chromium --headless --disable-gpu --no-pdf-header-footer --user-data-dir="$work/profile" \
		--print-to-pdf="$here/$name.pdf" "file://$work/$name.html" >/dev/null 2>&1
done
