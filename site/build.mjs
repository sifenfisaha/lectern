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
import { windows } from "./window.mjs"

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
writeFileSync(join(dist, "styles.css"), readFileSync(join(src, "styles.css"), "utf8") + "\n" + readFileSync(join(src, "app.css"), "utf8") + "\n/* ---- Fields, drawn by build.mjs ---- */\n" + fields
	+ '[data-theme="contrast"] .field {\n\tbackground: var(--bg);\n}\n')
cpSync(join(src, "site.js"), join(dist, "site.js"))
for (const folder of ["fonts", "img"]) cpSync(join(src, folder), join(dist, folder), { recursive: true })
cpSync(join(repo, "docs", "screenshots"), join(dist, "docs", "screenshots"), { recursive: true })
for (const file of ["favicon.svg", "mark.svg"]) cpSync(join(src, file), join(dist, file))
writeFileSync(join(dist, ".nojekyll"), "")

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
