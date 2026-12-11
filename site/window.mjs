// SPDX-License-Identifier: GPL-3.0-or-later
// Lectern's window, written as HTML for the website. It is drawn at the app's own sizes, with
// its colours (src/app/qml/Theme.qml) and its icons (Phosphor), so the pictures on the site are
// sharp at any size and follow the theme the site is showing. The words and numbers are the ones
// the acceptance scenarios put on screen.
import { readFileSync } from "node:fs"
import { dirname, join } from "node:path"
import { fileURLToPath } from "node:url"

const icons = join(dirname(fileURLToPath(import.meta.url)), "src", "icons")
const drawn = new Map()
function icon(name, extra = "") {
	if (!drawn.has(name)) drawn.set(name, /<svg[^>]*>(.*)<\/svg>/s.exec(readFileSync(join(icons, name + ".svg"), "utf8"))[1])
	return `<svg class="ph${extra ? " " + extra : ""}" viewBox="0 0 256 256" aria-hidden="true">${drawn.get(name)}</svg>`
}
const button = (name, state = "") => `<span class="a-btn${state ? " " + state : ""}">${icon(name)}</span>`

const railPages = ["books", "chart-bar", "cards", "graph", "puzzle-piece"]
const rail = at => `<div class="a-rail"><span class="a-logo">${icon("book-open-text-fill")}</span>${railPages.map((name, i) => `<span class="a-rail-btn${i === at ? " on" : ""}">${icon(name)}</span>`).join("")}<span class="a-rail-end"></span><span class="a-rail-btn">${icon("moon")}</span><span class="a-rail-btn">${icon("gear-six")}</span></div>`

/// The strip of tabs. `tabs` are [icon, title] pairs and `on` is the index of the one in front.
function tabStrip(tabs, on) {
	return `<div class="a-tabs">${tabs.map(([name, title], i) => `<span class="a-tab${i === on ? " on" : ""}">${icon(name)}<b>${title}</b>${i === on ? icon("x", "a-close") : ""}</span>`).join("")}<span class="a-btn a-plus">${icon("plus")}</span>
<span class="a-palette">${icon("magnifying-glass")}Commands, tabs, files<kbd>Ctrl+K</kbd></span>${button("corners-out")}</div>`
}

/// The toolbar of a document. `side` says whether the sidebar is open, `ink` is the colour in use.
function documentTools({ side, ink = "#ffd43b", zoom = "125%" }) {
	return `<div class="a-tools">${button("sidebar-simple", side ? "on" : "")}<i class="a-sep"></i>${button("arrow-left", "dim")}${button("arrow-right", "dim")}<span class="a-field">1</span><span class="a-of">of 1</span>
<span class="a-mid">${button("cursor-text", "on")}${button("hand")}<i class="a-sep"></i>${button("highlighter")}${button("text-underline")}${button("text-strikethrough")}${button("pen-nib")}${button("note-pencil")}${button("eraser")}<span class="a-ink" style="background:${ink}"></span><i class="a-sep"></i>${button("arrow-u-up-left", "dim")}${button("arrow-u-up-right", "dim")}</span>
<span class="a-end">${button("minus")}<span class="a-zoom">${zoom}</span>${button("plus")}<i class="a-sep"></i><span class="a-seg">${button("file")}${button("rows", "on")}${button("grid-four")}</span><i class="a-sep"></i>${button("magnifying-glass")}${button("speaker-high")}${button("dots-three")}</span></div>`
}

const sidePanels = ["list-bullets", "squares-four", "highlighter", "magnifying-glass", "paperclip", "seal-check"]
const sidebar = (on, content) => `<div class="a-side"><p class="a-side-pick"><span class="a-seg">${sidePanels.map((name, i) => button(name, i === on ? "on" : "")).join("")}</span></p>${content}</div>`

/// The sample paper the scenarios open, at the app's 125% zoom. `annotated` adds the highlight,
/// the note and the pen stroke that the annotation scenario makes.
function paper(annotated) {
	const quick = "quick brown fox jumps over the lazy dog"
	return `<div class="a-page">
<p class="a-title">Reading Machines: A Two Column Sample</p>
<div class="a-cols">
<div><p class="a-h">1 Introduction</p>
<p>Alpha paragraph begins the left column. The ${annotated ? `<mark>${quick}</mark>` : quick} while the careful reader follows each line from left to right. Selection must stay inside this column and never leak into the neighbouring one.</p>
<p>Second paragraph of the left column mentions <u>the specification</u> and continues with enough words to wrap across several lines so that the layout analysis has material to work with.</p>
<p class="a-h">2 Method</p>
<p>Bravo paragraph describes the method. We measure the time spent on every page, the speed in words per minute, and the history of sessions. See <u>the results section</u> for numbers.</p>
<span class="a-picture"></span>
<p>Charlie paragraph follows the picture. Dark mode must leave the picture alone and recolor only the paper and the ink around it.</p></div>
<div><p class="a-h">3 Results${annotated ? icon("chat-text-fill", "a-note") : ""}</p>
<p>Delta paragraph reports results. Highlights, ink strokes and notes are saved inside the file, so any other reader can show them again later.</p>
<p>Echo paragraph closes the first page with a long sentence that keeps going and going until the column is finally full of text, which makes the right column start with fresh content.</p>
<p class="a-h${annotated ? " a-struck" : ""}">4 Discussion</p>
<p>Foxtrot paragraph opens the discussion. The reader keeps a list of flashcards made from selected text and schedules each card with spaced repetition.</p>
<p>Golf paragraph adds more filler text. Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor incididunt ut labore et dolore magna aliqua. Ut enim ad minim veniam, quis nostrud exercitation ullamco laboris nisi ut aliquip ex ea commodo consequat.</p>
<p>Hotel paragraph continues. Duis aute irure dolor in reprehenderit in voluptate velit esse cillum dolore eu fugiat nulla pariatur. Excepteur sint occaecat cupidatat non proident, sunt in culpa qui officia deserunt mollit anim id est laborum.</p>
<p class="a-h">5 Conclusion</p>
<p>India paragraph concludes. A good reader stays out of the way and lets the text speak.</p></div>
</div>
</div>`
}

const annotations = `<p class="a-entry" style="--c:#8ce99a"><span>${icon("note-pencil")}Page 1</span>Check these numbers</p>
<p class="a-entry" style="--c:#8ce99a"><span>${icon("highlighter")}Page 1</span>quick brown fox jumps over the lazy dog</p>
<p class="a-entry" style="--c:#e03131"><span>${icon("pen-nib")}Page 1</span>Drawing</p>`

const frame = ({ extra = "", attrs = "", label, at = -1, body }) => `<div class="app${extra}"${attrs} role="img" aria-label="${label}">${rail(at)}<div class="a-main">${body}</div></div>`

/// A document open in the reader, with or without its annotations.
function reader({ label, annotated = false, extra = "" }) {
	return frame({
		extra, label,
		body: `${tabStrip([["books", "Library"], ["file-text", "Two Column Sample"]], 1)}${documentTools({ side: annotated, ink: annotated ? "#8ce99a" : "#ffd43b" })}
<div class="a-body">${annotated ? sidebar(2, annotations) : ""}<div class="a-canvas">${paper(annotated)}</div></div>`,
	})
}

// ---- The six study views ----

const grades = [["Again", "1 min", "danger"], ["Hard", "5 min", "warning"], ["Good", "10 min", "success"], ["Easy", "14 days", "accent"]]
const flashcards = `${tabStrip([["books", "Library"], ["cards", "Flashcards"], ["file-text", "Two Column Sample"]], 1)}
<div class="a-body v-cards">
<p class="v-top">${button("arrow-left")}<span><b>All decks</b>Study session</span><em>2 cards left<i></i></em></p>
<div class="v-card">${icon("pencil-simple", "v-edit")}<p class="v-eyebrow">Two Column Sample<b>New</b></p><p class="v-question">What does the quick brown fox jump over?</p><p class="v-answer">The quick brown fox jumps over the lazy dog</p><p class="v-source">${icon("arrow-square-out")}Two Column Sample, page 1</p></div>
<p class="v-grades">${grades.map(([name, due, tone], i) => `<span><i>${i + 1}</i><b style="--c:var(--a-${tone})">${name}</b>${due}</span>`).join("")}</p>
</div>`

function mindmap() {
	// Each branch is [y, title, colour, children]. `side` is 1 for the right of the root and -1 for the left.
	const branch = (side, y, title, c, kids = []) => {
		const w = title.length * 8.4 + 30, near = side > 0 ? 712 : 448, x = side > 0 ? 792 : 370 - w
		const edge = side > 0 ? x : x + w, far = side > 0 ? x + w : x
		let out = `<path d="M${near} 300C${(near + edge) / 2} 300 ${(near + edge) / 2} ${y} ${edge} ${y}" stroke="${c}" stroke-width="3"/><rect x="${x}" y="${y - 17}" width="${w}" height="34" rx="17" stroke="${c}" fill="${c}" fill-opacity=".2" stroke-width="2"/><text x="${x + w / 2}" y="${y + 5.5}" text-anchor="middle" class="v-branch">${title}</text>`
		kids.forEach((kid, i) => {
			const ky = y + (i - (kids.length - 1) / 2) * 38, kw = kid.length * 6.9, kx = far + side * 62
			out += `<path d="M${far} ${y}C${far + side * 34} ${y} ${far + side * 26} ${ky + 8} ${kx} ${ky + 8}h${side * kw}" stroke="${c}" stroke-width="2"/><text x="${side > 0 ? kx : kx - kw}" y="${ky}" class="v-leaf">${kid}</text>`
		})
		return out
	}
	return `${tabStrip([["books", "Library"], ["file-text", "The Lectern Handbook"], ["tree-structure", "Mind map · The Lectern Ha…"]], 2)}
<p class="a-bar">${icon("tree-structure", "v-accent")}<b>The Lectern Handbook</b><span>22 headings</span></p>
<div class="a-body v-map"><svg viewBox="0 0 1240 600" aria-hidden="true">
${branch(-1, 244, "3 Structure", "#b197fc", ["3.1 Outlines", "3.2 Mind Maps", "3.3 Linking Documents"])}
${branch(-1, 372, "4 Listening", "#74c0fc", ["4.1 Speech Rate", "4.2 Following Along", "4.3 When To Stop"])}
${branch(1, 166, "The Lectern Handbook", "#8eaaff")}
${branch(1, 210, "Contents", "#63e6be")}
${branch(1, 286, "1 The Reading Loop", "#ffd43b", ["1.1 Attention and Pace", "1.2 Measuring Time", "1.3 Taking Notes"])}
${branch(1, 410, "2 Memory", "#ff8787", ["2.1 Forgetting Curves", "2.2 Spaced Review", "2.3 Writing Good Cards"])}
<rect x="448" y="278" width="264" height="44" rx="22" class="v-root"/><text x="580" y="306.5" text-anchor="middle" class="v-root-text">The Lectern Handbook</text>
</svg></div>`
}

function graph() {
	const nodes = { fd: [300, 150, "Flashcard Design", "#63e6be"], rs: [196, 238, "Reading Speed", "#8eaaff"], sr: [266, 318, "Spaced Repetition", "#63e6be"], tb: [378, 280, "Typography Basics", "#5a6699"], cc: [476, 166, "Color And Contrast", "#5a6699"], mm: [282, 430, "Memory Models", "#2f9e77"] }
	const edges = [["fd", "rs", 1], ["fd", "sr", 1], ["rs", "tb"], ["tb", "cc"], ["sr", "mm"]]
	const line = ([a, b, on]) => {
		const [x1, y1] = nodes[a], [x2, y2] = nodes[b], length = Math.hypot(x2 - x1, y2 - y1), ux = (x2 - x1) / length, uy = (y2 - y1) / length
		return `<path d="M${x1 + ux * 12} ${y1 + uy * 12}L${x2 - ux * 13} ${y2 - uy * 13}" class="${on ? "v-edge on" : "v-edge"}" marker-end="url(#v-arrow${on ? "-on" : ""})"/>`
	}
	const link = (name, c) => `<p class="v-link">${icon("link", "")}<b style="color:${c}"></b>${name}<span>Link</span></p>`
	return `${tabStrip([["books", "Library"], ["graph", "Graph"], ["file-text", "Spaced Repetition"], ["file-text", "Memory Models"]], 1)}
<p class="a-bar"><b class="v-big">Graph</b><span>6 documents · 7 connections</span><em class="a-end"><span class="a-find">${icon("magnifying-glass")}Find a document</span><span class="v-chip">Links<i>7</i></span><span class="v-chip">Mentions<i>0</i></span><span class="v-chip">Similar<i>0</i></span></em></p>
<div class="a-body v-graph"><svg viewBox="0 0 640 520" aria-hidden="true"><defs><marker id="v-arrow" viewBox="0 0 8 8" refX="7" refY="4" markerWidth="7" markerHeight="7" orient="auto"><path d="M0 0 8 4 0 8z" class="v-tip"/></marker><marker id="v-arrow-on" viewBox="0 0 8 8" refX="7" refY="4" markerWidth="6" markerHeight="6" orient="auto"><path d="M0 0 8 4 0 8z" class="v-tip on"/></marker></defs>
${edges.map(line).join("")}<circle cx="300" cy="150" r="13" class="v-ring"/>
${Object.values(nodes).map(([x, y, name, c], i) => `<circle cx="${x}" cy="${y}" r="${i ? 8 : 9}" fill="${c}"/><text x="${x}" y="${y + 28}" text-anchor="middle" class="${i < 3 ? "v-leaf on" : "v-leaf"}">${name}</text>`).join("")}
</svg>
<div class="v-detail"><p class="v-doc"><span class="v-thumb"></span><span><i class="v-eyebrow"><b class="v-dot"></b>Document</i><b>Flashcard Design</b></span></p>
<p class="v-facts"><span><b>1</b>page</span><span><b>Not yet</b>read</span><span><b>Today</b>last opened</span></p>
<p class="v-actions"><span class="v-button on">${icon("book-open")}Open</span><span class="v-button">${icon("crosshair")}Centre</span></p>
<p class="v-eyebrow">Distinctive words</p><p class="v-words">${["question", "answer", "cloze", "wording", "card", "review"].map(word => `<span>${word}</span>`).join("")}</p>
<p class="v-eyebrow v-rule">Links to&nbsp; 2</p>${link("Reading Speed", "#8eaaff")}${link("Spaced Repetition", "#63e6be")}
<p class="v-eyebrow">Linked from&nbsp; 1</p>${link("Spaced Repetition", "#63e6be")}</div></div>`
}

const tiles = [["clock", "Time read", "<b>2</b> h <b>49</b> min", `<span class="v-up">${icon("trend-up")}Up 88% on last week</span>`], ["book-open", "Pages read", "<b>125</b>", "About 18 a day"], ["gauge", "Reading speed", "<b>203</b> words a minute", "55 pages an hour, all time"],
	["fire", "Streak", "<b>10</b> days", "Longest 12 days"], ["stack", "Sessions", "<b>14</b>", "12 min on average"]]
const days = [["Sat", 27.5], ["Sun", 11.5], ["Mon", 11], ["Tue", 18], ["Wed", 52], ["Thu", 20.5], ["Today", 1]]
const stats = `${tabStrip([["books", "Library"], ["chart-bar", "Reading stats"], ["file-text", "The Lectern Handbook"]], 1)}
<div class="a-body v-stats">
<p class="v-heading"><span><b>Reading stats</b>30 h 57 min across 7 documents</span><em><span class="a-seg v-range"><i class="on">7 days</i><i>30 days</i><i>12 weeks</i><i>Year</i></span></em></p>
<p class="v-tiles">${tiles.map(([name, title, value, note]) => `<span><i>${icon(name)}${title}</i><em>${value}</em>${note}</span>`).join("")}</p>
<div class="v-panel"><p class="v-panel-head"><span><b>Reading time</b>By day over the last 7 days</span><em>24 min a day on average</em></p>
<div class="v-chart"><i style="--at:100%">2 h</i><i style="--at:50%">1 h</i><i style="--at:0%">0</i><b class="v-average"></b>${days.map(([day, height]) => `<span${day === "Today" ? ' class="on"' : ""} data-day="${day}" style="--h:${height}%"></span>`).join("")}</div></div>
<div class="v-panel"><p class="v-panel-head"><span><b>Time per page</b>The Lectern Handbook, read most recently</span><em>16 of 16 pages read · 6 min a page</em></p></div>
</div>`

const change = (page, minus, plus, on) => `<div class="v-change${on ? " on" : ""}"><p><b>Changed</b><span>Page ${page}</span></p><p class="minus">${minus}</p><p class="plus">${plus}</p></div>`
const compare = `${tabStrip([["books", "Library"], ["columns", "Reading Room Memo ↔ R…"]], 1)}
<p class="a-tools">${button("list-dashes", "on")}<i class="a-sep"></i>${button("caret-up")}${button("caret-down")}<span class="v-count">Change 2 of 4</span><span class="a-mid v-tally"><i class="minus"></i>12 words removed<i class="plus"></i>46 words added</span></p>
<div class="a-body v-compare">
<div class="v-changes"><p class="v-changes-head"><b>Changes</b><span>4</span></p>
${change(1, "…sentence source figure pattern. Seating will <del>stay at forty</del> desks along the north wall. Reader…", "…sentence source figure pattern. Seating will <ins>grow to sixty</ins> desks along the north wall. Reader…")}
${change(1, "…The budget for new lamps is <del>two</del> thousand dollars. Paper review interval…", "…The budget for new lamps is <ins>three</ins> thousand dollars. Paper review interval…", true)}
${change(1, "…heading theory index review theory. A <del>follow up meeting is planned for next month.</del> Outline pattern source paper memory colu…", "…heading theory index review theory. A <ins>new rule allows quiet group study after four.</ins> Outline pattern source paper memory colu…")}</div>
<div class="v-pane"><p class="v-pane-head"><i class="minus"></i><b>v1.pdf</b><span>Page 2 of 2</span></p><div class="v-sheet"><p>Members agreed to keep the quiet rule in force. Measure paper glyph signal figure index sentence ink sentence measure graph. Answer note interval interval margin heading theory index review theory.</p><p>A <del>follow up meeting is planned for next month.</del> Outline pattern source paper memory column figure graph memory practice chapter chapter page memory practice. Card index note margin paper pattern speed source column recall speed column card session source.</p></div><div class="v-sheet"><p class="v-appendix">Appendix 1</p></div></div>
<div class="v-pane"><p class="v-pane-head"><i class="plus"></i><b>v2.pdf</b><span>Page 2 of 3</span></p><div class="v-sheet"><p>A <ins>new rule allows quiet group study after four.</ins> Outline pattern source paper memory column figure graph memory practice chapter chapter page memory practice.</p><p><ins>A follow up meeting is planned for next month. Margin page graph focus signal margin page.</ins></p></div></div>
</div>`

const field = (name, value) => `<p class="v-fact"><span>${name}</span>${value}</p>`
const signatures = `${tabStrip([["books", "Library"], ["file-text", "Two Column Sample"], ["file-text", "Reading Room Memo"]], 1)}${documentTools({ side: true })}
<div class="a-body">${sidebar(5, `<p class="v-quiet">1 signature</p><div class="v-signer"><span class="v-shield">${icon("shield-warning-fill")}</span><div><p class="v-name"><b>Test Signer</b>Signer not trusted<span>Signed 11 Dec 2026, 8:52 AM</span></p>
<p class="v-verdict">Nothing has changed since it was signed, but nothing on this computer vouches for who the signer is. It is one of your own identities, and others see the same until they trust your certificate.</p>
${field("Issued to", "Test Signer, signer@example.com, Lectern Tests")}${field("Issued by", "Test Signer (self-signed)")}${field("Certificate valid", "11 Dec 2026 to 11 Dec 2031")}${field("Covers", "The whole document")}${field("Reason", "Approved for testing")}${field("Place", "Addis Ababa")}</div></div>`)}<div class="a-canvas">${paper(false)}</div></div>`

const cases = [
	["flashcards", 2, "A flashcard showing its answer, with buttons to grade it Again, Hard, Good or Easy", flashcards],
	["mindmap", -1, "A mind map built from a book's headings", mindmap()],
	["graph", 3, "A graph of six documents joined by their links, with one document's details beside it", graph()],
	["stats", 1, "Reading stats for one week: time read, pages, speed, streak and a chart by day", stats],
	["compare", -1, "Two versions of a memo side by side with the changed words marked", compare],
	["signatures", -1, "The signatures panel showing the verdict on a signed document", signatures],
]

export const windows = {
	windowHero: reader({ label: "A two-column paper open in Lectern with a highlight, a red pen stroke and a note, and the list of annotations in the sidebar", annotated: true, extra: " app-whole rise" }),
	windowRead: reader({ label: "Lectern with a two-column paper open, drawn in the theme this site is showing", extra: " rise" }),
	windowAnnotate: `<div class="app-crop rise" role="img" aria-label="Close view of a page with a green highlight, a note marker and a red pen stroke under a heading">${paper(true)}</div>`,
	cases: cases.map(([id, at, label, body], i) => frame({ extra: ` app-case app-${id}`, attrs: ` id="case-${id}"${i ? " hidden" : ""}`, label, at, body }).replace('role="img"', 'role="tabpanel"')).join("\n"),
}
