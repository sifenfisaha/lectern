#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs the acceptance scenarios against a built Lectern and prints one line per feature.
#
# Usage: scripts/acceptance.sh [build dir] [output dir]
#
# Each scenario drives the real window in a private headless compositor (see headless-run.sh).
# Logs and screenshots land in the output folder, one subfolder per scenario. The exit status
# is the number of features that did not pass.
set -uo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
build="$(realpath "${1:-$root/build}")"
out="${2:-$root/tests/out/acceptance}"
app="$build/src/app/lectern"

[ -x "$app" ] || { echo "No lectern binary in $build. Build first: cmake --build $build" >&2; exit 2; }
mkdir -p "$out"
out="$(realpath "$out")"
[ -s "$root/tests/fixtures/big.pdf" ] || bash "$root/tests/fixtures/make-fixtures.sh" >/dev/null

# What each feature of the brief is checked by. Several scenarios are joined with "+".
features=(
	"Opens as a desktop window|smoke"
	"Single, continuous and 2x2 grid views|views"
	"Dark mode recolours pages and keeps pictures|themes"
	"Sepia and high-contrast themes|themes"
	"Reading stats: time per page, speed, history|reading+stats"
	"Highlights, ink and notes saved inside the PDF|annotate"
	"Fast scrolling in a 3008-page file|bigdoc+touchpad"
	"Smooth rendering, frame times measured|bigdoc+touchpad+graph+mindmap-large"
	"Multi-column text selection|select"
	"Restores scroll position, zoom and open tabs, after a quit and after a kill|session-1+session-2+session-killed-1+session-killed-2"
	"Side-by-side document comparison|compare"
	"Search with pattern matching|search"
	"Automatic text scan of image PDFs|ocr"
	"Attached files: view and extract|docpanels"
	"Digital signatures: verify and sign|docpanels"
	"Links with back and forward history|links"
	"Mind map from headings and notes|mindmap+mindmap-large+mindmap-states"
	"Graph linking the library's PDFs|graph+graph-edges"
	"Text to speech|speech+speech-missing"
	"Read-along highlighting in step with speech|speech+speech-estimated"
	"Plugins|plugins"
	"Focus mode hides all menus|focus"
	"Flashcards from selected text|flashcards"
	"Locked PDFs ask for a password|password"
	"Library with thumbnails and reading progress|library"
	"A PDF's own strings cannot restyle or flood the window|hostile"
)

# Reading aloud is driven through Qt's silent test engine, so the scenarios pass on a machine
# without a voice. Whether a real voice exists is asked of the app itself.
speech_note=""

# A name is a scenario file, or one run a second time in other conditions. Each gets the
# environment it needs beyond the defaults.
run_scenario() { # run_scenario <name>
	local name="$1" dir="$out/$1" file="$1"
	local -a env=(LECTERN_TIMEOUT=300)
	case "$name" in
		speech) env+=(LECTERN_SPEECH_BACKEND=mock) ;;
		# The words timed by Lectern, as for a voice that does not report them.
		speech-estimated) file=speech; env+=(LECTERN_SPEECH_BACKEND=mock LECTERN_SPEECH_WORDS=estimate) ;;
		session-1) rm -rf "$out/session-home"; mkdir -p "$out/session-home"; env+=(LECTERN_HOME="$out/session-home") ;;
		session-2) env+=(LECTERN_HOME="$out/session-home") ;;
		# The first run killed instead of closed: only what was saved along the way is left.
		session-killed-1) file=session-1; rm -rf "$out/killed-home"; mkdir -p "$out/killed-home"
			env+=(LECTERN_HOME="$out/killed-home" LECTERN_DRIVE_END=kill) ;;
		session-killed-2) file=session-2; env+=(LECTERN_HOME="$out/killed-home") ;;
	esac
	[ -f "$root/tests/ui/$file.qml" ] || { echo "missing" > "$out/$name.status"; return; }
	rm -rf "$dir"; mkdir -p "$dir"
	env "${env[@]}" "$root/scripts/headless-run.sh" "$app" --drive "$root/tests/ui/$file.qml" --out "$dir" > "$dir/log.txt" 2>&1
	echo "$?" > "$out/$name.status"
}

# Every scenario once, in the order the features name them.
declare -A seen
for feature in "${features[@]}"; do
	IFS=+ read -ra names <<< "${feature#*|}"
	for name in "${names[@]}"; do
		[ -n "${seen[$name]:-}" ] && continue
		seen[$name]=1
		printf 'running %-16s' "$name" >&2
		run_scenario "$name"
		printf '%s\n' "$(cat "$out/$name.status")" >&2
	done
done

# The two claims no scenario can make: the licence and the language. The windows are written in
# QML, whose bindings are JavaScript expressions, so the language rows say what they looked for.
static_failures=0
check() { # check <ok> <what>
	if [ "$1" = 0 ]; then printf 'PASS\t%s\n' "$2"; else printf 'FAIL\t%s\n' "$2"; static_failures=$((static_failures + 1)); fi
}
{
	grep -q "GNU GENERAL PUBLIC LICENSE" "$root/LICENSE" 2>/dev/null; check $? "Open source: LICENSE holds the GNU GPL"
	web="$(find "$root/src" -name '*.ts' -o -name '*.tsx' -o -name '*.js' -o -name '*.html' -o -name 'package.json' | head -1)"
	[ -z "$web" ]; check $? "No .ts, .tsx, .js, .html or package.json file under src/"
	! ldd "$app" | grep -qi "webengine\|electron\|chromium"; check $? "The binary links no web engine"
	file "$app" | grep -q "ELF 64-bit"; check $? "The app is a native ELF executable"
} > "$out/static.txt"

if ! "$root/scripts/headless-run.sh" "$app" --speech-check > "$out/speech-check.txt" 2>/dev/null; then
	speech_note="SILENT: every check passed on Qt's silent test engine. This machine has no speech engine, so no sound was made or checked."
fi

# The table. The rows are made here, not inside the pipeline that prints them: a pipeline runs
# in a subshell, and the count of failures would be lost with it.
failed=$static_failures
silent=0
rows=()
for feature in "${features[@]}"; do
	title="${feature%%|*}"
	IFS=+ read -ra names <<< "${feature#*|}"
	verdict=PASS; passed=0
	for name in "${names[@]}"; do
		status="$(cat "$out/$name.status" 2>/dev/null || echo missing)"
		count="$(grep -c '^PASS' "$out/$name/log.txt" 2>/dev/null || true)"
		passed=$((passed + ${count:-0}))
		[ "$status" = 0 ] && [ "${count:-0}" -gt 0 ] || verdict=FAIL
		[ "$status" = missing ] && verdict=MISSING
	done
	[ "$verdict" = PASS ] || failed=$((failed + 1))
	# Without a voice the speech rows are not called a pass: nothing was heard.
	case "${feature#*|}" in speech*) [ "$verdict" = PASS ] && [ -n "$speech_note" ] && { verdict=SILENT; silent=$((silent + 1)); } ;; esac
	rows+=("$(printf '%s\t%s\t%s\t%s' "$verdict" "$passed" "$title" "${feature#*|}")")
done
{
	printf 'RESULT\tCHECKS\tFEATURE\tSCENARIOS\n'
	printf '%s\n' "${rows[@]}"
	sed 's/^\(PASS\|FAIL\)\t/\1\t-\t/; s/$/\tstatic/' "$out/static.txt"
} | tee "$out/summary.tsv" | column -t -s $'\t'

[ "$silent" -eq 0 ] || { echo; echo "$speech_note"; }
echo
echo "Measurements and notes from the scenarios:"
grep -h '^NOTE' "$out"/*/log.txt 2>/dev/null | sed 's/^NOTE /  /'
echo
if [ "$silent" -gt 0 ]; then
	echo "$failed not passing, $silent passed without sound. Logs and screenshots: $out"
else
	echo "$failed not passing. Logs and screenshots: $out"
fi
exit "$failed"
