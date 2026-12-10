// SPDX-License-Identifier: GPL-3.0-or-later
// The theme swatches, the marks that draw themselves as a section comes into view, the
// install tabs and the copy buttons.
(function () {
	const root = document.documentElement

	// Themes. The choice is kept for the next visit.
	const swatches = document.querySelectorAll("[data-theme-set]")
	function showTheme() {
		const current = root.dataset.theme || "light"
		swatches.forEach(button => button.setAttribute("aria-pressed", String(button.dataset.themeSet === current)))
	}
	swatches.forEach(button => {
		button.addEventListener("click", () => {
			const theme = button.dataset.themeSet
			if (theme === "light") delete root.dataset.theme
			else root.dataset.theme = theme
			try { localStorage.setItem("lectern-theme", theme) } catch (e) {}
			showTheme()
		})
	})
	showTheme()

	// A watched element gets `seen` once, when it scrolls into view.
	const watched = document.querySelectorAll("[data-watch]")
	const seen = element => {
		element.classList.add("seen")
		element.querySelectorAll(":scope > .rise, :scope .chapter-head .rise").forEach(child => child.classList.add("seen"))
	}
	if ("IntersectionObserver" in window) {
		const observer = new IntersectionObserver(entries => {
			for (const entry of entries) {
				if (!entry.isIntersecting) continue
				seen(entry.target)
				observer.unobserve(entry.target)
			}
		}, { rootMargin: "0px 0px -12% 0px" })
		watched.forEach(element => observer.observe(element))
	} else {
		watched.forEach(seen)
	}

	// Tabs.
	document.querySelectorAll("[data-tabs]").forEach(group => {
		const tabs = group.querySelectorAll("[role=tab]")
		tabs.forEach(tab => {
			tab.addEventListener("click", () => {
				tabs.forEach(other => {
					const chosen = other === tab
					other.setAttribute("aria-selected", String(chosen))
					document.getElementById(other.getAttribute("aria-controls")).hidden = !chosen
				})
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
