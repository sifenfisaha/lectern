// SPDX-License-Identifier: GPL-3.0-or-later
// Builds the website into site/dist: the home page, and one page for each guide in docs/.
//
//   node site/build.mjs
//
// It needs Node 20 or later and nothing else. The Markdown reader is vendored in site/vendor.
import { cpSync, mkdirSync, readFileSync, rmSync, writeFileSync } from "node:fs"
import { dirname, join } from "node:path"
import { fileURLToPath } from "node:url"
import { marked } from "./vendor/marked.esm.js"

const site = dirname(fileURLToPath(import.meta.url))
const repo = join(site, "..")
const src = join(site, "src")
const dist = join(site, "dist")
const github = "https://github.com/sifenfisaha/lectern/blob/main/"
const releases = "https://github.com/sifenfisaha/lectern/releases"

const version = /project\(Lectern VERSION ([0-9.]+)/.exec(readFileSync(join(repo, "CMakeLists.txt"), "utf8"))[1]
const layout = readFileSync(join(src, "layout.html"), "utf8")

/// The guides, in the order the sidebar lists them. `file` is relative to the repository.
const guides = [
	{ group: "Using Lectern", slug: "", file: "docs/README.md", title: "Overview" },
	{ group: "Using Lectern", slug: "building", file: "docs/building.md" },
	{ group: "Using Lectern", slug: "shortcuts", file: "docs/shortcuts.md" },
	{ group: "Using Lectern", slug: "plugins", file: "docs/plugins.md" },
	{ group: "Using Lectern", slug: "data-and-privacy", file: "docs/data-and-privacy.md" },
	{ group: "Using Lectern", slug: "known-limits", file: "docs/known-limits.md" },
	{ group: "Working on Lectern", slug: "architecture", file: "docs/architecture.md" },
	{ group: "Working on Lectern", slug: "module-guide", file: "docs/module-guide.md" },
	{ group: "Working on Lectern", slug: "testing", file: "docs/testing.md" },
	{ group: "Working on Lectern", slug: "releasing", file: "docs/releasing.md" },
	{ group: "Working on Lectern", slug: "changelog", file: "CHANGELOG.md" },
]
for (const guide of guides) {
	guide.markdown = readFileSync(join(repo, guide.file), "utf8")
	guide.title ??= /^# (.+)$/m.exec(guide.markdown)[1]
}

const escapeHtml = text => text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;")
const fill = (template, values) => template.replace(/\{\{(\w+)\}\}/g, (_, key) => {
	if (!(key in values)) throw new Error(`the template asks for ${key}`)
	return values[key]
})

function page(path, values) {
	const file = join(dist, path, "index.html")
	mkdirSync(dirname(file), { recursive: true })
	writeFileSync(file, fill(layout, { docsCurrent: "", version, ...values }))
}

/// Where a link written in a guide leads on the site. `from` is the guide that holds it.
function resolve(href, from) {
	if (/^(https?:|mailto:|#)/.test(href)) return href
	const [path, anchor = ""] = href.split("#")
	const target = join(dirname(from.file), path).replace(/\\/g, "/")
	const up = from.slug === "" ? "" : "../"
	const guide = guides.find(other => other.file === target)
	if (guide) return up + (guide.slug === "" ? (up === "" ? "./" : "") : guide.slug + "/") + (anchor ? "#" + anchor : "")
	if (target.startsWith("docs/screenshots/")) return up + target.slice("docs/".length)
	// Anything else is a file of the repository, which GitHub shows.
	return github + target + (anchor ? "#" + anchor : "")
}

function render(guide) {
	const renderer = new marked.Renderer()
	const slugs = new Map()
	renderer.heading = function ({ tokens, depth }) {
		const html = this.parser.parseInline(tokens)
		let slug = html.replace(/<[^>]+>/g, "").toLowerCase().replace(/[^\w\s-]/g, "").trim().replace(/\s+/g, "-")
		const count = slugs.get(slug) ?? 0
		slugs.set(slug, count + 1)
		if (count > 0) slug += "-" + count
		return `<h${depth} id="${slug}">${html}</h${depth}>\n`
	}
	renderer.link = function ({ href, title, tokens }) {
		const text = this.parser.parseInline(tokens)
		return `<a href="${escapeHtml(resolve(href, guide))}"${title ? ` title="${escapeHtml(title)}"` : ""}>${text}</a>`
	}
	renderer.image = function ({ href, text }) {
		return `<img loading="lazy" src="${escapeHtml(resolve(href, guide))}" alt="${escapeHtml(text)}">`
	}
	return marked.parse(guide.markdown, { renderer, gfm: true })
}

function sidebar(current) {
	const up = current.slug === "" ? "" : "../"
	let html = ""
	for (const group of [...new Set(guides.map(guide => guide.group))]) {
		html += `<p class="label">${group}</p>\n<ul>\n`
		for (const guide of guides.filter(guide => guide.group === group)) {
			const href = up + (guide.slug === "" ? (up === "" ? "./" : "") : guide.slug + "/")
			html += `<li><a href="${href}"${guide === current ? ' aria-current="page"' : ""}>${escapeHtml(guide.title)}</a></li>\n`
		}
		html += "</ul>\n"
	}
	return html
}

function pager(current) {
	const at = guides.indexOf(current)
	const up = current.slug === "" ? "" : "../"
	const link = (guide, label) => guide
		? `<a href="${up + (guide.slug === "" ? (up === "" ? "./" : "") : guide.slug + "/")}"><span class="label">${label}</span>${escapeHtml(guide.title)}</a>`
		: "<span></span>"
	return `<nav class="pager" aria-label="Guides">${link(guides[at - 1], "Before")}${link(guides[at + 1], "Next")}</nav>`
}

/// The stripes of a `.field`, as one CSS background: bands, each cut into blocks that fade
/// between the field's three greens. The same seed always draws the same field. `upright`
/// gives columns, otherwise rows. Colours stay variables, so each theme tints its own.
function field(seed, upright, bands) {
	// Mulberry32: small, seeded, and good enough to scatter stripes.
	const random = () => {
		seed = (seed + 0x6d2b79f5) | 0
		let t = Math.imul(seed ^ (seed >>> 15), 1 | seed)
		t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t
		return ((t ^ (t >>> 14)) >>> 0) / 4294967296
	}
	const tones = [["0", "1"], ["1", "0"], ["1", "2"], ["2", "1"], ["0", "1"], ["1", "1"], ["0", "2"]]
	// A background position in percent is measured against the room the layer leaves over.
	const at = (start, size) => (size >= 100 ? 0 : (start / (100 - size)) * 100).toFixed(2) + "%"
	const layers = []
	let across = 0
	while (across < 100) {
		let width = Math.min(100 - across, (100 / bands) * (0.6 + 1.1 * random()))
		// The last band takes a sliver that would be left over.
		if (100 - across - width < 50 / bands) width = 100 - across
		const cuts = [0, 22 + 40 * random(), 100]
		if (random() < 0.5) cuts.splice(2, 0, cuts[1] + (100 - cuts[1]) * (0.35 + 0.4 * random()))
		for (let i = 0; i + 1 < cuts.length; ++i) {
			const [from, to] = tones[Math.floor(random() * tones.length)]
			const length = cuts[i + 1] - cuts[i]
			// A hair wider and longer than its slot, so no seam shows between neighbours.
			const w = (width + 0.2).toFixed(2) + "%", l = (length + 0.2).toFixed(2) + "%"
			const turn = upright ? "0deg" : "90deg"
			const place = upright ? `${at(across, width + 0.2)} ${at(cuts[i], length + 0.2)} / ${w} ${l}` : `${at(cuts[i], length + 0.2)} ${at(across, width + 0.2)} / ${l} ${w}`
			layers.push(`linear-gradient(${turn}, var(--field-${from}), var(--field-${to})) ${place} no-repeat`)
		}
		across += width
	}
	// The mid green lies under every stripe, for the hair of room rounding can leave.
	return [...layers, "var(--field-1)"].join(",\n\t\t")
}
const fields = [["rows", 11, false, 9], ["cols-a", 23, true, 8], ["cols-b", 41, true, 8]]
	.map(([name, seed, upright, bands]) => `.field-${name} {\n\tbackground:\n\t\t${field(seed, upright, bands)};\n}\n`)
	.join("")

rmSync(dist, { recursive: true, force: true })
mkdirSync(dist, { recursive: true })
writeFileSync(join(dist, "styles.css"), readFileSync(join(src, "styles.css"), "utf8") + "\n/* ---- Fields, drawn by build.mjs ---- */\n" + fields
	+ '[data-theme="contrast"] .field {\n\tbackground: var(--bg);\n}\n')
cpSync(join(src, "site.js"), join(dist, "site.js"))
for (const folder of ["fonts", "img"]) cpSync(join(src, folder), join(dist, folder), { recursive: true })
cpSync(join(repo, "docs", "screenshots"), join(dist, "docs", "screenshots"), { recursive: true })
for (const file of ["favicon.svg", "mark.svg"]) cpSync(join(src, file), join(dist, file))
writeFileSync(join(dist, ".nojekyll"), "")

// Lectern's window, drawn in HTML so it stays sharp at any size and takes the site's theme.
// Headings are real text. Paragraphs are filler lines, except the one the annotations sit on.
const icon = d => `<svg viewBox="0 0 16 16" aria-hidden="true">${d}</svg>`
const filler = (lines, last, link = -1) => `<p class="app-fill">${Array.from({ length: lines }, (_, i) =>
	i === lines - 1 ? `<i style="width:${last}%"></i>` : i === link ? '<i class="has-link"></i>' : "<i></i>").join("")}</p>`
function paper(annotated) {
	const opening = annotated
		? '<p class="app-text">Alpha paragraph begins the left column. The <mark>quick brown fox jumps over the lazy dog</mark> while the careful reader follows each line from left to right. Selection must stay inside this column and never leak into the neighbouring one.</p>'
		: filler(5, 62)
	const note = annotated ? `<span class="app-note">${icon('<path d="M2.5 3h11v8H8l-3 2.5V11H2.5z"/>')}</span>` : ""
	return `<div class="app-page">
<p class="app-title">Reading Machines: A Two Column Sample</p>
<div class="app-cols">
<div><p class="app-h">1 Introduction</p>${opening}${filler(4, 48, 1)}<p class="app-h">2 Method</p>${filler(4, 40, 3)}<span class="app-picture"></span>${filler(3, 55)}</div>
<div><p class="app-h">3 Results${note}</p>${filler(3, 70)}${filler(4, 58)}<p class="app-h${annotated ? " app-struck" : ""}">4 Discussion</p>${filler(3, 66)}${filler(6, 44)}${filler(5, 52)}<p class="app-h">5 Conclusion</p>${filler(2, 60)}</div>
</div>
</div>`
}
function appWindow({ label, annotated = false, extra = "" }) {
	const rail = ['<path d="M3 3v10M6.5 3v10M10 3.5l3 9.5"/>', '<path d="M3 13V8M8 13V3M13 13V6"/>', '<rect x="2.5" y="5" width="9" height="8" rx="1.5"/><path d="M5 3h7.5a1 1 0 0 1 1 1v6.5"/>',
		'<circle cx="4" cy="11.5" r="1.7"/><circle cx="12" cy="11.5" r="1.7"/><circle cx="8" cy="4" r="1.7"/><path d="M7 5.5 5 10M9 5.5l2 4.5"/>', '<path d="M3 5h3a1.5 1.5 0 1 1 3 0h4v3a1.5 1.5 0 1 0 0 3v2.5H3z"/>']
	const tools = [icon('<path d="M3.5 12.5 6 13l6.5-6.5-2.5-2.5L3.5 10.5zM2.5 14.5h11"/>'), '<b class="u">U</b>', '<b class="s">S</b>', icon('<path d="M3 13l1-3.5L10.5 3 13 5.5 6.5 12zM9 4.5 11.5 7"/>'), icon('<path d="M3 3.5h10v7H8l-3 2.5v-2.5H3z"/>')]
	const side = annotated ? `<div class="app-side">
<p class="app-side-title">Annotations</p>
<p class="app-entry" style="--c:#40c057"><span>Page 1</span>Check these numbers</p>
<p class="app-entry" style="--c:#8ce99a"><span>Page 1</span>quick brown fox jumps over the lazy dog</p>
<p class="app-entry" style="--c:#fa5252"><span>Page 1</span>Drawing</p>
</div>` : ""
	return `<div class="app rise${extra}" role="img" aria-label="${label}">
<div class="app-rail"><span class="app-logo"></span>${rail.map(d => `<span>${icon(d)}</span>`).join("")}</div>
<div class="app-main">
<div class="app-tabs"><span class="app-tab">Library</span><span class="app-tab on">${icon('<path d="M4 2.5h5.5L12 5v8.5H4zM9.5 2.5V5H12"/>')}Two Column Sample<em>×</em></span><span class="app-plus">+</span></div>
<div class="app-tools"><span class="app-icon${annotated ? " on" : ""}">${icon('<rect x="2.5" y="3" width="11" height="10" rx="1.5"/><path d="M6 3v10"/>')}</span><span class="app-icon dim">${icon('<path d="M10 4 6 8l4 4"/>')}</span><span class="app-icon dim">${icon('<path d="M6 4l4 4-4 4"/>')}</span><span class="app-field">1</span><span class="app-of">of 1</span><span class="app-group"><span class="app-icon on">${icon('<path d="M8 3v10M6 3h4M6 13h4"/>')}</span>${tools.map(t => `<span class="app-icon">${t}</span>`).join("")}<span class="app-ink"></span></span></div>
<div class="app-body">${side}<div class="app-view">${paper(annotated)}</div></div>
</div>
</div>`
}
const windows = {
	windowHero: appWindow({ label: "A two-column paper open in Lectern with a highlight, a red pen stroke and a note, and the list of annotations in the sidebar", annotated: true, extra: " app-whole" }),
	windowRead: appWindow({ label: "Lectern with a two-column paper open, drawn in the theme this site is showing" }),
	windowAnnotate: `<div class="app-crop rise" role="img" aria-label="Close view of a page with a green highlight, a note marker and a red pen stroke under a heading">${paper(true)}</div>`,
}

// The six study views, each in Lectern's window with only its tab strip.
const railIcons = ['<path d="M3 3v10M6.5 3v10M10 3.5l3 9.5"/>', '<path d="M3 13V8M8 13V3M13 13V6"/>', '<rect x="2.5" y="5" width="9" height="8" rx="1.5"/><path d="M5 3h7.5a1 1 0 0 1 1 1v6.5"/>',
	'<circle cx="4" cy="11.5" r="1.7"/><circle cx="12" cy="11.5" r="1.7"/><circle cx="8" cy="4" r="1.7"/><path d="M7 5.5 5 10M9 5.5l2 4.5"/>', '<path d="M3 5h3a1.5 1.5 0 1 1 3 0h4v3a1.5 1.5 0 1 0 0 3v2.5H3z"/>']
function caseWindow({ id, tab, at, label, body, hidden }) {
	return `<div class="app app-case" id="case-${id}" role="tabpanel" aria-label="${label}"${hidden ? " hidden" : ""}>
<div class="app-rail"><span class="app-logo"></span>${railIcons.map((d, i) => `<span${i === at ? ' class="on"' : ""}>${icon(d)}</span>`).join("")}</div>
<div class="app-main">
<div class="app-tabs"><span class="app-tab">Library</span><span class="app-tab on">${tab}<em>×</em></span><span class="app-plus">+</span></div>
${body}
</div>
</div>`
}
const lines = (count, last) => filler(count, last)
const cases = [
	{
		id: "flashcards", tab: "Flashcards", at: 2, label: "A flashcard showing its answer, with buttons to grade it Again, Hard, Good or Easy",
		body: `<div class="v v-cards">
<p class="v-head"><b>All decks</b><span>Study session</span></p>
<div class="v-card"><p class="v-tag">Two Column Sample</p><p class="v-q">What does the quick brown fox jump over?</p><p class="v-a">The quick brown fox jumps over the lazy dog</p><p class="v-src">Two Column Sample, page 1</p></div>
<p class="v-grades">${[["Again", "1 min", "#fa5252"], ["Hard", "5 min", "#ffa94d"], ["Good", "10 min", "#69db7c"], ["Easy", "14 days", "#74c0fc"]].map(([name, due, c]) => `<span style="--c:${c}"><b>${name}</b>${due}</span>`).join("")}</p>
</div>`,
	},
	{
		id: "mindmap", tab: "Mind map · The Lectern Handbook", at: 3, label: "A mind map built from a book's headings",
		body: (() => {
			// A tree that grows to the right, so its root and first branches are what the cell shows.
			const branch = (y, text, c, kids) => {
				const w = text.length * 6.6 + 22, x = 196
				let out = `<path d="M150 200C176 200 170 ${y} ${x} ${y}" stroke="${c}"/><rect x="${x}" y="${y - 13}" width="${w}" height="26" rx="13" stroke="${c}" class="v-node"/><text x="${x + w / 2}" y="${y + 4}" text-anchor="middle" class="v-strong">${text}</text>`
				kids.forEach((kid, i) => {
					const ky = y + (i - (kids.length - 1) / 2) * 30, start = x + w, kx = start + 30, kw = kid.length * 5.6
					out += `<path d="M${start} ${y}C${start + 18} ${y} ${start + 12} ${ky + 5} ${kx} ${ky + 5}h${kw}" stroke="${c}"/><text x="${kx}" y="${ky}" class="v-kid">${kid}</text>`
				})
				return out
			}
			return `<div class="v v-map"><p class="v-head"><b>The Lectern Handbook</b><span>22 headings · 1 highlight</span></p><svg class="v-draw" viewBox="0 0 560 400" aria-hidden="true">
${branch(56, "1 The Reading Loop", "#ffd43b", ["1.1 Attention and Pace", "1.2 Measuring Time"])}
${branch(152, "2 Memory", "#ff8787", ["2.1 Forgetting Curves", "2.2 Spaced Review"])}
${branch(248, "3 Structure", "#b197fc", ["3.1 Outlines", "3.2 Mind Maps"])}
${branch(344, "4 Listening", "#74c0fc", ["4.1 Speech Rate", "4.2 Following Along"])}
<rect x="6" y="183" width="144" height="34" rx="17" class="v-root"/><text x="78" y="205" text-anchor="middle" class="v-strong">The Lectern Handbook</text>
</svg></div>`
		})(),
	},
	{
		id: "graph", tab: "Graph", at: 3, label: "A graph of six documents joined by their links",
		body: (() => {
			const nodes = { fd: [200, 90, "Flashcard Design", "#63e6be"], rs: [120, 160, "Reading Speed", "#91a7ff"], sr: [176, 228, "Spaced Repetition", "#63e6be"], tb: [268, 196, "Typography Basics", "#748ffc"], cc: [338, 104, "Color And Contrast", "#748ffc"], mm: [196, 330, "Memory Models", "#38d9a9"] }
			const edges = [["fd", "rs", 1], ["fd", "sr", 1], ["rs", "tb"], ["tb", "cc"], ["sr", "mm"]]
			return `<div class="v v-graph"><div><p class="v-head"><b>Graph</b><span>6 documents · 7 connections</span></p><svg class="v-draw" viewBox="0 0 420 400" aria-hidden="true">
${edges.map(([a, b, on]) => `<path d="M${nodes[a][0]} ${nodes[a][1]}L${nodes[b][0]} ${nodes[b][1]}" class="${on ? "v-edge on" : "v-edge"}"/>`).join("")}
<circle cx="200" cy="90" r="11" class="v-ring"/>
${Object.values(nodes).map(([x, y, name, c]) => `<circle cx="${x}" cy="${y}" r="6" fill="${c}"/><text x="${x}" y="${y + 22}" text-anchor="middle" class="v-kid">${name}</text>`).join("")}
</svg></div>
<div class="v-detail"><p class="v-tag">Document</p><p class="v-q">Flashcard Design</p><p class="v-src">1 page · opened today</p>
<p class="v-tag">Links to 2</p><p class="v-link">Reading Speed</p><p class="v-link">Spaced Repetition</p>
<p class="v-tag">Linked from 1</p><p class="v-link">Spaced Repetition</p></div></div>`
		})(),
	},
	{
		id: "stats", tab: "Reading stats", at: 1, label: "Reading stats for one week: time read, pages, speed, streak and a chart by day",
		body: `<div class="v v-stats"><p class="v-head"><b>Reading stats</b><span>30 h 57 min across 7 documents</span></p>
<p class="v-tiles">${[["Time read", "2 h 49 min", "Up 68% on last week"], ["Pages read", "125", "About 18 a day"], ["Reading speed", "203", "words a minute"], ["Streak", "10 days", "Longest 12 days"]].map(([name, value, note]) => `<span><i>${name}</i><b>${value}</b>${note}</span>`).join("")}</p>
<div class="v-chart"><p class="v-tag">Reading time, by day</p><p class="v-bars">${[["Sat", 30], ["Sun", 12], ["Mon", 11], ["Tue", 18], ["Wed", 52], ["Thu", 20], ["Today", 100]].map(([day, h]) => `<span style="--h:${h}">${day}</span>`).join("")}</p></div></div>`,
	},
	{
		id: "compare", tab: "Compare · Reading Room Memo", at: -1, label: "Two versions of a memo side by side with the changed words marked",
		body: `<div class="v v-compare"><div class="v-changes"><p class="v-head"><b>Changes</b><span>2 of 4</span></p>
<p class="v-change"><span>Changed · page 1</span>desks along the <del>north</del> <ins>east</ins> wall</p>
<p class="v-change on"><span>Changed · page 1</span>lamps is <del>two</del> <ins>three</ins> thousand dollars</p>
<p class="v-change"><span>Added · page 2</span><ins>A follow up meeting is planned</ins></p></div>
<div class="v-pane"><p class="v-tag">v1.pdf</p>${lines(3, 100)}<p class="app-fill"><i></i><i class="v-del"></i><i style="width:70%"></i></p>${lines(4, 55)}${lines(3, 80)}</div>
<div class="v-pane"><p class="v-tag">v2.pdf</p>${lines(3, 100)}<p class="app-fill"><i></i><i class="v-ins"></i><i style="width:70%"></i></p>${lines(4, 55)}<p class="app-fill"><i class="v-ins" style="--to:100%"></i><i class="v-ins" style="--to:100%;width:60%"></i></p></div></div>`,
	},
	{
		id: "signatures", tab: "Two Column Sample", at: -1, label: "The signatures panel showing the verdict on a signed document",
		body: `<div class="v v-sign"><div class="v-detail"><p class="v-tag">1 signature</p><p class="v-q">Test Signer</p><p class="v-verdict">Nothing has changed since it was signed</p>
<p class="v-tag">Covers</p><p class="v-link">The whole document</p><p class="v-tag">Reason</p><p class="v-link">Approved for testing</p><p class="v-tag">Certificate</p><p class="v-link">Valid until 11 Dec 2031</p></div>
<div class="app-view">${paper(false)}</div></div>`,
	},
]
windows.cases = cases.map((c, i) => caseWindow({ ...c, hidden: i > 0 })).join("\n")

const describe = "Lectern is a PDF reader for Linux. It saves your highlights and notes inside the PDF, makes flashcards from the text you select, and never connects to the network."
page("", {
	root: "",
	title: "Lectern, a PDF reader for Linux",
	description: describe,
	content: fill(readFileSync(join(src, "home.html"), "utf8"), {
		root: "",
		version,
		...windows,
		release: `${releases}/tag/v${version}`,
		download: `${releases}/download/v${version}`,
	}),
})

for (const guide of guides) {
	const root = guide.slug === "" ? "../" : "../../"
	page(join("docs", guide.slug), {
		root,
		docsCurrent: ' aria-current="page"',
		title: `${guide.title} · Lectern`,
		description: describe,
		content: `<div class="sheet"><div class="doc pad">
<nav class="doc-nav" aria-label="Documentation">
${sidebar(guide)}</nav>
<article class="prose">
${render(guide)}
${pager(guide)}
</article>
</div></div>`,
	})
}

console.log(`built ${guides.length + 1} pages for Lectern ${version} in ${dist}`)
