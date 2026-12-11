// SPDX-License-Identifier: GPL-3.0-or-later
// The theme swatches, the pieces that rise as they come into view, the tabs and the copy
// buttons.
(function () {
	const root = document.documentElement

	// Themes. The choice is kept for the next visit.
	const swatches = document.querySelectorAll("[data-theme-set]")
	function showTheme() {
		const current = root.dataset.theme || "dark"
		swatches.forEach(button => button.setAttribute("aria-pressed", String(button.dataset.themeSet === current)))
	}
	swatches.forEach(button => {
		button.addEventListener("click", () => {
			const theme = button.dataset.themeSet
			if (theme === "dark") delete root.dataset.theme
			else root.dataset.theme = theme
			try { localStorage.setItem("lectern-theme", theme) } catch (e) {}
			showTheme()
		})
	})
	showTheme()

	// A rising element gets `seen` once, when it scrolls into view.
	const rising = document.querySelectorAll(".rise")
	if ("IntersectionObserver" in window) {
		const observer = new IntersectionObserver(entries => {
			for (const entry of entries) {
				if (!entry.isIntersecting) continue
				entry.target.classList.add("seen")
				observer.unobserve(entry.target)
			}
		}, { rootMargin: "0px 0px -8% 0px" })
		rising.forEach(element => observer.observe(element))
	} else {
		rising.forEach(element => element.classList.add("seen"))
	}

	// Tabs. A group marked `data-hover` also follows the pointer, so a list of rows can be
	// scanned without a click. Arrow keys move along the row of tabs.
	document.querySelectorAll("[data-tabs]").forEach(group => {
		const tabs = [...group.querySelectorAll("[role=tab]")]
		const choose = tab => {
			tabs.forEach(other => {
				const chosen = other === tab
				other.setAttribute("aria-selected", String(chosen))
				other.tabIndex = chosen ? 0 : -1
				document.getElementById(other.getAttribute("aria-controls")).hidden = !chosen
			})
		}
		tabs.forEach((tab, index) => {
			tab.tabIndex = tab.getAttribute("aria-selected") === "true" ? 0 : -1
			tab.addEventListener("click", () => choose(tab))
			if (group.hasAttribute("data-hover")) tab.addEventListener("pointerenter", () => choose(tab))
			tab.addEventListener("keydown", event => {
				const step = { ArrowDown: 1, ArrowRight: 1, ArrowUp: -1, ArrowLeft: -1 }[event.key]
				if (!step) return
				event.preventDefault()
				const next = tabs[(index + step + tabs.length) % tabs.length]
				next.focus()
				choose(next)
			})
		})
	})

	// Copy. The button says so for a moment.
	document.querySelectorAll("[data-copy]").forEach(button => {
		button.addEventListener("click", async () => {
			const scope = button.closest(".listing") || document
			const source = scope.querySelector(button.dataset.copy)
			if (!source) return
			try {
				await navigator.clipboard.writeText(source.innerText.trim())
				button.textContent = "Copied"
			} catch (e) {
				button.textContent = "Select and copy"
			}
			setTimeout(() => { button.textContent = "Copy" }, 1600)
		})
	})
})()
