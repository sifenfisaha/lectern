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
	writeFileSync(file, fill(layout, { docsCurrent: "", ...values }))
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

rmSync(dist, { recursive: true, force: true })
mkdirSync(dist, { recursive: true })
for (const file of ["styles.css", "site.js"]) cpSync(join(src, file), join(dist, file))
for (const folder of ["fonts", "img"]) cpSync(join(src, folder), join(dist, folder), { recursive: true })
cpSync(join(repo, "docs", "screenshots"), join(dist, "docs", "screenshots"), { recursive: true })
cpSync(join(src, "favicon.svg"), join(dist, "favicon.svg"))
writeFileSync(join(dist, ".nojekyll"), "")

const describe = "Lectern is a desktop PDF reader for long, careful reading. It keeps your highlights inside the PDF and turns what you read into flashcards, mind maps and a graph of your library."
page("", {
	root: "",
	title: "Lectern, a PDF reader for long, careful reading",
	description: describe,
	content: fill(readFileSync(join(src, "home.html"), "utf8"), {
		root: "",
		version,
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
