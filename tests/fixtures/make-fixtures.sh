#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Regenerates the test PDFs in this directory from src/. Needs chromium, qpdf, poppler-utils
# and ImageMagick. The outputs are committed, so running the tests does not need this script.
# big.pdf is not committed; this script builds it on demand.
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

python3 -I "$here/src/gen.py" "$work/html"
cp "$here/src/twocol.html" "$work/html/twocol.html"

print_pdf() { # print_pdf <html> <pdf>
	chromium --headless --disable-gpu --no-pdf-header-footer --generate-pdf-document-outline \
		--print-to-pdf="$2" "file://$1" >/dev/null 2>&1
}

for name in twocol book v1 v2 scan-source; do
	print_pdf "$work/html/$name.html" "$work/$name.pdf"
done
mkdir -p "$here/library"
for html in "$work"/html/library/*.html; do
	print_pdf "$html" "$here/library/$(basename "${html%.html}").pdf"
done
mkdir -p "$here/library-extra"
for html in "$work"/html/library-extra/*.html; do
	print_pdf "$html" "$here/library-extra/$(basename "${html%.html}").pdf"
done
cp "$work/twocol.pdf" "$work/book.pdf" "$work/v1.pdf" "$work/v2.pdf" "$here/"

# scanned.pdf: the scan source as page images only, with no text layer.
pdftoppm -r 150 -png "$work/scan-source.pdf" "$work/scan"
# The PNGs carry their density in pixels per centimetre, so the unit must be set with the value.
magick "$work"/scan-*.png -units PixelsPerInch -density 150 "$here/scanned.pdf"

# attachments.pdf: twocol.pdf with two embedded files.
printf 'Meeting notes\nBring the lamp budget.\n' > "$work/notes.txt"
printf 'page,seconds\n1,42\n2,58\n' > "$work/reading.csv"
qpdf "$here/twocol.pdf" --add-attachment "$work/notes.txt" --description="Plain text notes" -- \
	--add-attachment "$work/reading.csv" --mimetype=text/csv -- "$here/attachments.pdf"

# encrypted.pdf: opens with the password "reader".
qpdf --encrypt reader owner 256 -- "$here/twocol.pdf" "$here/encrypted.pdf"

# big.pdf: the book repeated until it has about 3000 pages.
pages="$(qpdf --show-npages "$here/book.pdf")"
copies=$(( 3000 / pages + 1 ))
args=()
for _ in $(seq "$copies"); do args+=("$here/book.pdf" "1-z"); done
qpdf --empty --pages "${args[@]}" -- "$here/big.pdf"

for f in "$here"/*.pdf "$here"/library/*.pdf; do
	printf '%-28s %5s pages %8s bytes\n' "$(basename "$f")" "$(qpdf --show-npages "$f" 2>/dev/null || echo '?')" "$(stat -c %s "$f")"
done
