# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes PDFs whose strings a careless reader would mishandle. Run: python3 -I make.py

markup.pdf  Its title, author, outline entry, notes and attachment carry markup. A reader that
            guesses the format of what it shows draws them bold and red.
long.pdf    Every string is over 5,000 characters: the title and the other document properties,
            an outline entry, a note and its author, a highlight's comment, a link's address,
            an attachment's name and description. Each starts with a word that says what it is.
longword-a.pdf, longword-b.pdf
            One page whose middle "word" has 6,000 letters, a in one file and b in the other:
            what a comparison or a list of keywords would show of it.
"""
import pathlib

HERE = pathlib.Path(__file__).resolve().parent
RED = '<font color="#ff0000">RED RED RED</font>'


def lit(text):
    data = text.encode("latin-1")
    return b"(" + data.replace(b"\\", b"\\\\").replace(b"(", b"\\(").replace(b")", b"\\)") + b")"


def long(word):
    return word + " " + "word " * 1000


def write_pdf(path, info, outline, note, note_author, comment, uri, attachment, description,
              body="A link sits on this line of text."):
    objects = []

    def add(body=None):
        objects.append(body)
        return len(objects)

    catalog, pages, font = add(), add(), add(b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>")
    stream = (b"BT /F1 18 Tf 72 720 Td (Hostile strings) Tj ET\n"
              b"BT /F1 12 Tf 72 690 Td " + lit(body) + b" Tj ET")
    contents = add(b"<< /Length %d >>\nstream\n" % len(stream) + stream + b"\nendstream")
    page = add()
    annotations = [
        add(b"<< /Type /Annot /Subtype /Text /Rect [400 700 420 720] /Name /Note /NM (note-1) /T " + lit(note_author)
            + b" /Contents " + lit(note) + b" >>"),
        add(b"<< /Type /Annot /Subtype /Highlight /Rect [72 716 220 736] /QuadPoints [72 736 220 736 72 716 220 716]"
            b" /C [1 0.9 0.2] /NM (highlight-1) /Contents " + lit(comment) + b" >>"),
        add(b"<< /Type /Annot /Subtype /Link /Rect [72 686 300 704] /Border [0 0 0] /A << /S /URI /URI " + lit(uri) + b" >> >>"),
    ]
    objects[page - 1] = (b"<< /Type /Page /Parent %d 0 R /MediaBox [0 0 612 792] /Contents %d 0 R"
                         b" /Resources << /Font << /F1 %d 0 R >> >> /Annots [%s] >>"
                         % (pages, contents, font, b" ".join(b"%d 0 R" % a for a in annotations)))
    objects[pages - 1] = b"<< /Type /Pages /Kids [%d 0 R] /Count 1 >>" % page

    outlines, item = add(), add()
    objects[outlines - 1] = b"<< /Type /Outlines /First %d 0 R /Last %d 0 R /Count 1 >>" % (item, item)
    objects[item - 1] = b"<< /Title " + lit(outline) + b" /Parent %d 0 R /Dest [%d 0 R /XYZ 0 740 0] >>" % (outlines, page)

    data = b"attached text\n"
    embedded = add(b"<< /Type /EmbeddedFile /Subtype /text#2Fplain /Length %d >>\nstream\n" % len(data) + data + b"\nendstream")
    spec = add(b"<< /Type /Filespec /F " + lit(attachment) + b" /UF " + lit(attachment) + b" /Desc " + lit(description)
               + b" /EF << /F %d 0 R >> >>" % embedded)
    objects[catalog - 1] = (b"<< /Type /Catalog /Pages %d 0 R /Outlines %d 0 R /Names << /EmbeddedFiles << /Names [(key) %d 0 R] >> >> >>"
                            % (pages, outlines, spec))
    information = add(b"<< " + b" ".join(b"/" + key.encode() + b" " + lit(value) for key, value in info.items()) + b" >>")

    parts = [b"%PDF-1.7\n"]
    offsets = []
    size = len(parts[0])
    for number, body in enumerate(objects, 1):
        offsets.append(size)
        parts.append(b"%d 0 obj\n" % number + body + b"\nendobj\n")
        size += len(parts[-1])
    xref = b"xref\n0 %d\n0000000000 65535 f \n" % (len(objects) + 1) + b"".join(b"%010d 00000 n \n" % o for o in offsets)
    trailer = (b"trailer\n<< /Size %d /Root %d 0 R /Info %d 0 R >>\nstartxref\n%d\n%%%%EOF\n"
               % (len(objects) + 1, catalog, information, size))
    path.write_bytes(b"".join(parts) + xref + trailer)
    print(path.name, path.stat().st_size, "bytes")


write_pdf(HERE / "markup.pdf",
          info={"Title": "<b>Bold</b> " + RED + " <i>slanted</i>", "Author": "<u>Under</u> " + RED},
          outline=RED + " outline", note=RED + " note", note_author="<b>Reviewer</b>", comment=RED + " comment",
          uri="https://example.com/?q=<b>bold</b>", attachment=RED + ".txt", description=RED + " description")
write_pdf(HERE / "long.pdf",
          info={"Title": long("Title"), "Author": long("Author"), "Subject": long("Subject"), "Keywords": long("Keywords"),
                "Creator": long("Creator"), "Producer": long("Producer")},
          outline=long("Outline"), note=long("Note"), note_author=long("Reviewer"), comment=long("Comment"),
          uri="https://example.com/?q=" + "a" * 5000, attachment="n" * 5000 + ".txt", description=long("Described"))
for letter in "ab":
    write_pdf(HERE / f"longword-{letter}.pdf",
              info={"Title": "Long word " + letter}, outline="Start", note="note", note_author="Reviewer", comment="comment",
              uri="https://example.com/", attachment="notes.txt", description="notes",
              body="Opening words stay the same. " + letter * 6000 + " closing words.")
