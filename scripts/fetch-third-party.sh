#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Fetch the vendored third-party files into third_party/. Safe to rerun: existing files are kept.
# Sources are pinned. The fonts are committed, so a normal build needs no network.
# Usage: scripts/fetch-third-party.sh [--with-pico]
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
tp="$root/third_party"
cdn="https://cdn.jsdelivr.net"

fetch() { # fetch <url> <dest>
	local url="$1" dest="$2"
	[ -s "$dest" ] && return 0
	mkdir -p "$(dirname "$dest")"
	curl -fsSL --retry 3 --max-time 120 -o "$dest.part" "$url"
	mv "$dest.part" "$dest"
}
export -f fetch

# SVOX Pico text-to-speech engine and voices, from the gmn/nanotts mirror of the AOSP sources.
# Optional and off by default: Lectern does not build or ship it. The code is published as
# Apache-2.0 and the voice data is binary only. The mirror carries a takedown notice from 2017
# in which a third party claims code in two front-end files, src/pico2wave.c there and an
# Android wrapper elsewhere, and disputes that SVOX wrote it. Neither file is fetched here.
# The dispute is not settled by that: read the notice before you ship any of this.
# Pass --with-pico to fetch it for experiments. The folder is ignored by git.
if [ "${1:-}" = "--with-pico" ]; then
	pico_ref="gmn/nanotts@master"
	pico_list="$(curl -fsSL --retry 3 --max-time 60 "https://data.jsdelivr.com/v1/packages/gh/$pico_ref?structure=flat")"
	printf '%s' "$pico_list" | python3 -I -c '
	import json, sys
	for f in json.load(sys.stdin)["files"]:
	    n = f["name"]
	    if n.startswith("/svoxpico/") and n.endswith((".c", ".h")):
	        print(n, "pico/lib/" + n.rsplit("/", 1)[1])
	    elif n.startswith("/lang/") and n.endswith(".bin"):
	        print(n, "pico/lang/" + n.rsplit("/", 1)[1])
	    elif n == "/LICENSE":
	        print(n, "pico/LICENSE")
	' | while read -r src dest; do printf '%s %s\n' "$cdn/gh/$pico_ref$src" "$tp/$dest"; done \
		| xargs -P 8 -n 2 bash -c 'fetch "$0" "$1"'
fi

# Inter typeface (SIL OFL 1.1).
fetch "$cdn/gh/rsms/inter@v4.1/docs/font-files/InterVariable.ttf" "$tp/fonts/inter/InterVariable.ttf"
fetch "$cdn/gh/rsms/inter@v4.1/LICENSE.txt" "$tp/fonts/inter/LICENSE.txt"

# Phosphor icons (MIT), regular and fill weights with their codepoint tables.
ph="$cdn/npm/@phosphor-icons/web@2.1.1"
fetch "$ph/src/regular/Phosphor.ttf" "$tp/fonts/phosphor/Phosphor.ttf"
fetch "$ph/src/regular/style.css" "$tp/fonts/phosphor/regular.css"
fetch "$ph/src/fill/Phosphor-Fill.ttf" "$tp/fonts/phosphor/Phosphor-Fill.ttf"
fetch "$ph/src/fill/style.css" "$tp/fonts/phosphor/fill.css"
fetch "$ph/LICENSE" "$tp/fonts/phosphor/LICENSE"

echo "third_party ready:"
du -sh "$tp"/* | sed 's/^/  /'
