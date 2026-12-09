# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes the mind map's test PDFs. Run: python3 -I make-fixtures.py

plain.pdf      one page of body text in one size, with no outline and no headings: the empty map.
outline300.pdf 20 chapters of 14 sections, 300 headings in its outline: the large map.
"""
import pathlib

HERE = pathlib.Path(__file__).resolve().parent


def escape(text):
    return text.replace("\\", "\\\\").replace("(", "\\(").replace(")", "\\)")


def text_stream(lines):
    """lines: (size, x, y, text) from the bottom left of a 612 x 792 page."""
    out = ["BT"]
    for size, x, y, text in lines:
        out.append(f"/F1 {size} Tf 1 0 0 1 {x} {y} Tm ({escape(text)}) Tj")
    out.append("ET")
    return "\n".join(out).encode("latin-1")


def write_pdf(path, pages, outline=None):
    """pages: a content stream per page. outline: [(title, page, y, children)]."""
    objects = []

    def add(body):
        objects.append(body)
        return len(objects)

    catalog = add(None)
    tree = add(None)
    font = add(b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>")
    page_ids = []
    for stream in pages:
        contents = add(b"<< /Length %d >>\nstream\n" % len(stream) + stream + b"\nendstream")
        page_ids.append(add(b"<< /Type /Page /Parent %d 0 R /MediaBox [0 0 612 792] /Contents %d 0 R"
                            b" /Resources << /Font << /F1 %d 0 R >> >> >>" % (tree, contents, font)))
    objects[tree - 1] = b"<< /Type /Pages /Kids [%s] /Count %d >>" % (
        b" ".join(b"%d 0 R" % p for p in page_ids), len(page_ids))

    def add_items(entries, parent):
        ids = [add(None) for _ in entries]
        total = 0
        for i, (title, page, y, children) in enumerate(entries):
            fields = [b"/Title (%s)" % escape(title).encode("latin-1"), b"/Parent %d 0 R" % parent,
                      b"/Dest [%d 0 R /XYZ 0 %d 0]" % (page_ids[page], y)]
            if i > 0:
                fields.append(b"/Prev %d 0 R" % ids[i - 1])
            if i + 1 < len(ids):
                fields.append(b"/Next %d 0 R" % ids[i + 1])
            if children:
                first, last, count = add_items(children, ids[i])
                fields += [b"/First %d 0 R" % first, b"/Last %d 0 R" % last, b"/Count %d" % count]
                total += count
            objects[ids[i] - 1] = b"<< " + b" ".join(fields) + b" >>"
        return ids[0], ids[-1], total + len(entries)

    if outline:
        root = add(None)
        first, last, count = add_items(outline, root)
        objects[root - 1] = b"<< /Type /Outlines /First %d 0 R /Last %d 0 R /Count %d >>" % (first, last, count)
        objects[catalog - 1] = b"<< /Type /Catalog /Pages %d 0 R /Outlines %d 0 R >>" % (tree, root)
    else:
        objects[catalog - 1] = b"<< /Type /Catalog /Pages %d 0 R >>" % tree

    pdf = bytearray(b"%PDF-1.4\n")
    offsets = []
    for number, body in enumerate(objects, start=1):
        offsets.append(len(pdf))
        pdf += b"%d 0 obj\n" % number + body + b"\nendobj\n"
    xref = len(pdf)
    pdf += b"xref\n0 %d\n0000000000 65535 f \n" % (len(objects) + 1)
    for offset in offsets:
        pdf += b"%010d 00000 n \n" % offset
    pdf += b"trailer\n<< /Size %d /Root %d 0 R >>\nstartxref\n%d\n%%%%EOF\n" % (len(objects) + 1, catalog, xref)
    path.write_bytes(bytes(pdf))


PLAIN = [
    "Reading slowly is not the same as reading badly. A reader who stops to think",
    "about a sentence often remembers the whole page better than one who hurries",
    "through it. The pauses are where the understanding happens, and a good reader",
    "learns to welcome them rather than to fight them.",
    "",
    "This page has no headings and no table of contents. Every line is set in the",
    "same type, so nothing on it stands out as the start of a section.",
]

TOPICS = ["Attention", "Memory", "Notes", "Pace", "Review", "Outlines", "Questions", "Margins",
          "Summaries", "Listening", "Links", "Cards", "Habits", "Focus", "Rereading", "Drafts",
          "Sources", "Reading aloud", "Diagrams", "Endings"]
SECTIONS = 14


def main():
    write_pdf(HERE / "plain.pdf", [text_stream([(11, 72, 760 - 14 * i, line) for i, line in enumerate(PLAIN)])])

    pages, outline = [], []
    for c, topic in enumerate(TOPICS):
        lines = [(20, 72, 740, f"{c + 1} {topic}")]
        children = []
        for s in range(SECTIONS):
            y = 700 - 46 * s
            title = f"{c + 1}.{s + 1} {topic}, part {s + 1}"
            lines += [(13, 72, y, title), (10, 72, y - 16, "Body text of this section, kept short on purpose.")]
            children.append((title, c, y + 13, None))
        pages.append(text_stream(lines))
        outline.append((f"{c + 1} {topic}", c, 760, children))
    write_pdf(HERE / "outline300.pdf", pages, outline)


if __name__ == "__main__":
    main()
