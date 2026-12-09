#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes the HTML sources for the generated test PDFs into the directory given as argv[1].

The text is deterministic, so tests can assert on exact phrases and page positions.
"""
import random
import sys
from pathlib import Path

out = Path(sys.argv[1])
out.mkdir(parents=True, exist_ok=True)

WORDS = ("reader page margin note memory recall interval attention column glyph ink paper "
         "sentence chapter figure index theory practice pattern signal habit session focus "
         "speed measure review answer question card link graph outline heading source method").split()

def prose(rng, sentences):
    parts = []
    for _ in range(sentences):
        n = rng.randint(9, 17)
        words = [rng.choice(WORDS) for _ in range(n)]
        parts.append(" ".join(words).capitalize() + ".")
    return " ".join(parts)

CSS = """
@page { size: A5; margin: 16mm; }
body { font-family: "Liberation Serif", serif; font-size: 11pt; line-height: 1.4; }
h1 { font-family: "Liberation Sans", sans-serif; font-size: 20pt; break-before: page; margin: 0 0 5mm; }
h2 { font-family: "Liberation Sans", sans-serif; font-size: 14pt; margin: 6mm 0 2mm; }
h3 { font-family: "Liberation Sans", sans-serif; font-size: 11.5pt; margin: 4mm 0 1mm; }
p { margin: 0 0 3mm; text-align: justify; }
.title { font-size: 28pt; font-family: "Liberation Sans", sans-serif; margin-top: 50mm; break-before: auto; }
.toc a { display: block; margin: 1mm 0; }
"""

def page(title, body, css=CSS, author="Lectern Fixtures"):
    return (f'<!doctype html><html><head><meta charset="utf-8"><title>{title}</title>'
            f'<meta name="author" content="{author}"><style>{css}</style></head><body>{body}</body></html>')

# book.pdf: a title page, a contents page with internal links, and four chapters.
rng = random.Random(7)
chapters = [
    ("The Reading Loop", ["Attention and Pace", "Measuring Time", "Taking Notes"]),
    ("Memory", ["Forgetting Curves", "Spaced Review", "Writing Good Cards"]),
    ("Structure", ["Outlines", "Mind Maps", "Linking Documents"]),
    ("Listening", ["Speech Rate", "Following Along", "When To Stop"]),
]
body = ['<h1 class="title">The Lectern Handbook</h1><p>A generated book for tests.</p>',
        '<h1>Contents</h1><div class="toc">']
for ci, (chapter, _) in enumerate(chapters, 1):
    body.append(f'<a href="#ch{ci}">Chapter {ci}. {chapter}</a>')
body.append('<a href="https://example.org/handbook">Project home page</a></div>')
for ci, (chapter, sections) in enumerate(chapters, 1):
    body.append(f'<h1 id="ch{ci}">{ci} {chapter}</h1>')
    body.append(f'<p>Chapter {ci} opens with the marker phrase <b>keystone{ci}</b>. {prose(rng, 4)}</p>')
    for si, section in enumerate(sections, 1):
        body.append(f'<h2 id="ch{ci}s{si}">{ci}.{si} {section}</h2>')
        for pi in range(3):
            body.append(f'<p>{prose(rng, 5)}</p>')
        if si == 2:
            body.append(f'<h3>{ci}.{si}.1 A Closer Look</h3><p>The quiet zebra waits at marker zebra{ci}. {prose(rng, 4)}</p>')
    body.append(f'<p>See also <a href="#ch{(ci % len(chapters)) + 1}">the next chapter</a>.</p>')
(out / "book.html").write_text(page("The Lectern Handbook", "".join(body)))

# v1.pdf and v2.pdf: the same two-page memo with known edits.
MEMO = [
    "The committee met on Monday to review the reading room plan.",
    "Seating will stay at forty desks along the north wall.",
    "Opening hours remain nine to five on weekdays.",
    "The budget for new lamps is two thousand dollars.",
    "Members agreed to keep the quiet rule in force.",
    "A follow up meeting is planned for next month.",
]
def memo(lines, extra_pages):
    rng2 = random.Random(11)
    b = ['<h1 style="break-before:auto">Reading Room Memo</h1>']
    b += [f"<p>{line} {prose(rng2, 2)}</p>" for line in lines]
    for i in range(extra_pages):
        b.append(f'<h1>Appendix {i + 1}</h1><p>{prose(random.Random(100 + i), 12)}</p>')
    return page("Reading Room Memo", "".join(b))
v2 = list(MEMO)
v2[1] = "Seating will grow to sixty desks along the north wall."
v2[3] = "The budget for new lamps is three thousand dollars."
v2.insert(5, "A new rule allows quiet group study after four.")
(out / "v1.html").write_text(memo(MEMO, 1))
(out / "v2.html").write_text(memo(v2, 1))

# scan-source.pdf: large clean text that OCR reads reliably; it is rasterized into scanned.pdf.
scan_css = CSS.replace("font-size: 11pt", "font-size: 15pt")
scan = ('<h1 style="break-before:auto">Scanned Report</h1>'
        '<p>This page is an image without a text layer. The reader must recognize the words '
        'by itself. The marker word is LANTERN and the year is 1987.</p>'
        '<p>Second paragraph of the scan mentions a quiet library and forty wooden desks.</p>'
        '<h1>Second Scan Page</h1><p>The second page of the scan holds the marker word HARBOR '
        'and a short sentence about ships.</p>')
(out / "scan-source.html").write_text(page("Scanned Report", scan, scan_css))

# library/: six short papers that cite and link each other, for the document graph.
LIB = {
    "Spaced Repetition": ("Ada Field", "memory interval review recall card forgetting schedule",
                          ["Memory Models", "Flashcard Design"]),
    "Memory Models": ("Ben Okoro", "memory recall forgetting curve model decay strength",
                      ["Spaced Repetition"]),
    "Flashcard Design": ("Cleo Marsh", "card question answer cloze review memory wording",
                         ["Spaced Repetition", "Reading Speed"]),
    "Reading Speed": ("Dan Reyes", "reading speed words minute pace attention session measure",
                      ["Typography Basics"]),
    "Typography Basics": ("Eve Lind", "typography glyph column margin line spacing contrast paper",
                          ["Color And Contrast"]),
    "Color And Contrast": ("Finn Adler", "color contrast dark mode sepia luminance paper ink",
                           []),
}
lib = out / "library"
lib.mkdir(exist_ok=True)
for title, (author, vocab, cites) in LIB.items():
    r = random.Random(title)
    vocab_words = vocab.split()
    def para(n):
        s = []
        for _ in range(n):
            k = r.randint(8, 14)
            s.append(" ".join(r.choice(vocab_words + WORDS[:6]) for _ in range(k)).capitalize() + ".")
        return " ".join(s)
    b = [f'<h1 style="break-before:auto">{title}</h1><p><i>{author}</i></p>',
         f'<h2>Abstract</h2><p>{para(4)}</p><h2>Discussion</h2><p>{para(6)}</p>']
    if cites:
        b.append('<h2>Related work</h2>')
        for c in cites:
            fname = c.replace(" ", "-") + ".pdf"
            b.append(f'<p>This builds on the paper titled {c}, available as <a href="{fname}">{fname}</a>. {para(1)}</p>')
    (lib / (title.replace(" ", "-") + ".html")).write_text(page(title, "".join(b), author=author))

# library-extra/: two more papers for the graph's other edge kinds. Both share the vocabulary of
# "Memory Models", so they are similar to it. The first also names it without linking to it,
# which is a mention.
EXTRA = {
    "Forgetting Curves": ("Gil Hart", "As the paper titled Memory Models shows, recall fades along a curve."),
    "Decay Models": ("Hana Ito", "Strength decays unless a review restores it."),
}
extra = out / "library-extra"
extra.mkdir(exist_ok=True)
vocab_words = LIB["Memory Models"][1].split()
for title, (author, opening) in EXTRA.items():
    r = random.Random(title)
    def para(n):
        s = []
        for _ in range(n):
            k = r.randint(8, 14)
            s.append(" ".join(r.choice(vocab_words) for _ in range(k)).capitalize() + ".")
        return " ".join(s)
    b = [f'<h1 style="break-before:auto">{title}</h1><p><i>{author}</i></p>',
         f'<h2>Abstract</h2><p>{opening} {para(4)}</p><h2>Discussion</h2><p>{para(6)}</p>']
    (extra / (title.replace(" ", "-") + ".html")).write_text(page(title, "".join(b), author=author))
