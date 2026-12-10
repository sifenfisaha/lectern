#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Fails when a Text item under src/app does not say how its text is to be read.
#
# A Text item that sets no textFormat guesses: a string that looks like markup is drawn as
# markup. A PDF's title, a file's name and a plugin's command all reach such items, so a title
# of "<b>x</b>" came out bold. Every item says Text.PlainText, or names the format it needs and
# escapes what it shows.
root="$(cd "$(dirname "$0")/.." && pwd)"
find "$root/src/app" -name '*.qml' | sort | xargs awk '
    function report() { printf "%s:%d: Text sets no textFormat\n", file, opened; missing++ }
    FNR == 1 { if (depth > 0 && !stated) report(); depth = 0 }
    {
        line = $0
        sub(/\/\/.*$/, "", line)
        if (depth == 0 && line ~ /(^|[^A-Za-z0-9_.])Text[ \t]*\{/) {
            depth = 0; stated = 0; opened = FNR; file = FILENAME; inside = 1
            sub(/^.*Text[ \t]*\{/, "{", line)
        } else if (depth == 0) {
            next
        }
        # Only the item itself counts, not an item nested in it.
        at = depth
        for (i = 1; i <= length(line); i++) {
            c = substr(line, i, 1)
            if (c == "{") at++
            else if (c == "}") at--
            else if (at == 1 && substr(line, i, 11) == "textFormat:") stated = 1
            if (at == 0) break
        }
        depth = at
        if (depth == 0) { if (!stated) report(); inside = 0 }
    }
    END { if (missing) { printf "%d Text items guess their format\n", missing; exit 1 } }
'
