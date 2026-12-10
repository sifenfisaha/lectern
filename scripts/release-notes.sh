#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Prints the part of CHANGELOG.md that belongs to one version, for the release page.
#
# Usage: scripts/release-notes.sh 0.1.0
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
version="${1:?usage: $0 <version>}"
notes="$(awk -v heading="## $version" '
	index($0, heading) == 1 { found = 1; next }
	found && /^## / { exit }
	found { print }
' "$root/CHANGELOG.md")"
[ -n "${notes//[[:space:]]/}" ] || { echo "$0: CHANGELOG.md has no section for $version" >&2; exit 1; }
printf '%s\n' "$notes"
