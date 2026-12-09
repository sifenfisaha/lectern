#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds hostile.pdf: twocol.pdf carrying attachments that a careless reader would mishandle.
# A name that climbs out of the folder, two attachments that save under one name, a picture,
# a nested PDF, a script, an archive, and a "text" file whose bytes are binary.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
fixtures=$(dirname "$here")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

printf 'This file tried to leave the folder it was saved in.\n' > "$work/escape.txt"
printf 'First notes.\n' > "$work/notes-a.txt"
printf 'Second notes, same name.\n' > "$work/notes-b.txt"
printf '#!/bin/sh\necho "attachments can run code"\n' > "$work/install.sh"
printf 'looks like text\0\1\2\3 but is not\n' > "$work/fake.txt"
(cd "$work" && printf 'inside the archive\n' > inner.txt && python3 -c 'import sys, zipfile; z = zipfile.ZipFile(sys.argv[1], "w"); z.write("inner.txt"); z.close()' archive.zip)
pdftoppm -png -r 24 -singlefile "$fixtures/twocol.pdf" "$work/page"

qpdf "$fixtures/twocol.pdf" \
	--add-attachment "$work/escape.txt" --key=escape --filename=../../escape.txt --mimetype=text/plain -- \
	--add-attachment "$work/notes-a.txt" --key=notes-a --filename=notes.txt -- \
	--add-attachment "$work/notes-b.txt" --key=notes-b --filename=sub/notes.txt -- \
	--add-attachment "$work/page.png" --key=picture --filename=page.png --mimetype=image/png --description="The first page as a picture" -- \
	--add-attachment "$fixtures/v1.pdf" --key=nested --filename=nested.pdf --mimetype=application/pdf -- \
	--add-attachment "$work/install.sh" --key=script --filename=install.sh -- \
	--add-attachment "$work/archive.zip" --key=archive --filename=archive.zip --mimetype=application/zip -- \
	--add-attachment "$work/fake.txt" --key=fake --filename=fake.txt --mimetype=text/plain -- \
	--deterministic-id "$here/hostile.pdf"
