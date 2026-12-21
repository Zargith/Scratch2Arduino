// Second line of defence for audit #311: the page is the only one that may be in the main window,
// because every page loaded there gets the bridge (open, save, update, Live). The documentation
// links are handled by their own click handler (Tutorials.tsx) and the sanitizer keeps no link to
// another site; this guard stops what is left: a middle click, or a link no handler took.

/** True when following the link would leave the page: anything but a fragment of the page itself. */
export function leavesThePage(link: Element): boolean {
	return !(link.getAttribute("href") ?? "").trim().startsWith("#");
}

/** Cancels the default action of every click on a link that would leave the page. Returns the way to stop it. */
export function installNavigationGuard(target: Document = document): () => void {
	const guard = (event: MouseEvent) => {
		if (event.defaultPrevented || !(event.target instanceof Element)) return;
		const link = event.target.closest("a, area");
		if (link && leavesThePage(link)) event.preventDefault();
	};
	// In the bubbling phase on the document: the handlers of the page ran first and may have taken the click.
	// auxclick is the middle click, which no onClick handler sees; Enter on a link comes as a click.
	target.addEventListener("click", guard);
	target.addEventListener("auxclick", guard);
	// A file or a link dropped on the window would be opened in it.
	const noDrop = (event: DragEvent) => event.preventDefault();
	target.addEventListener("dragover", noDrop);
	target.addEventListener("drop", noDrop);
	return () => {
		target.removeEventListener("click", guard);
		target.removeEventListener("auxclick", guard);
		target.removeEventListener("dragover", noDrop);
		target.removeEventListener("drop", noDrop);
	};
}
