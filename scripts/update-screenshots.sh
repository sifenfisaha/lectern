#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copies the README's screenshots out of an acceptance run, so the pictures in the docs are
# what the scenarios saw.
#
# Usage: scripts/update-screenshots.sh [acceptance output dir]
#
# Run scripts/acceptance.sh first. For pictures at twice the detail, run it with
# LECTERN_SCREEN=3200x2000 LECTERN_SCALE=2.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
from="${1:-$root/tests/out/acceptance}"
to="$root/docs/screenshots"

# <picture in docs/screenshots> <scenario>/<screenshot>
pictures=(
	"reading annotate/annotate-reopened"
	"dark themes/themes-dark"
	"compare compare/compare-1-light"
	"mindmap mindmap/mindmap-1-light"
	"graph graph/graph-7-dark"
	"stats stats/stats-2-week-light"
	"flashcards flashcards/flashcards-5-study-back-light"
)

mkdir -p "$to"
for picture in "${pictures[@]}"; do
	read -r name source <<< "$picture"
	[ -f "$from/$source.png" ] || { echo "$0: $from/$source.png is missing. Run scripts/acceptance.sh first." >&2; exit 1; }
	cp "$from/$source.png" "$to/$name.png"
	echo "$name.png  <-  $source.png"
done
