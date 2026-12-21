// HTML and SVG inserted with dangerouslySetInnerHTML go through DOMPurify first. Today both come
// from us (the bundled documentation, the diagram drawn by the core with its texts escaped), but a
// later bug letting a project or library string through would otherwise reach the page as markup,
// and from there the bridge (files, uploads). The Content-Security-Policy is the second line.
import DOMPurify from "dompurify";

/** True for a link that stays in the page: a fragment, or a relative path of the docs (audit #311). */
// The browser ignores tabs, newlines and spaces inside a URL ("ht<tab>tps:" is https:), so they go first.
const staysInside = (href: string): boolean => {
	const url = [...href].filter((character) => character.charCodeAt(0) > 0x20).join("");
	return url.startsWith("#") || !/^(?:[a-z][a-z0-9+.-]*:|\/\/|\\)/i.test(url);
};

// A link to another site would load it in the main window, where it would find the whole bridge (open,
// save, update, Live): the docs keep no such link, whatever the click that follows it (audit #311).
DOMPurify.addHook("afterSanitizeAttributes", (node) => {
	if (node.nodeName === "A" && !staysInside(node.getAttribute("href") ?? "")) {
		node.removeAttribute("href");
		node.removeAttribute("target");
	}
});

/** The documentation page made by marked: plain HTML, no SVG, MathML, forms or frames. */
export function safeHtml(html: string): string {
	return DOMPurify.sanitize(html, {
		USE_PROFILES: { html: true },
		// map and area: an image map is a link no handler of the docs would take.
		FORBID_TAGS: ["form", "input", "button", "select", "textarea", "style", "map", "area"],
	});
}

/** The board diagram: SVG only, with the data-* attributes the simulator reads. */
export function safeSvg(svg: string): string {
	return DOMPurify.sanitize(svg, {
		USE_PROFILES: { svg: true, svgFilters: true },
		// No links in the drawing: they would leave the editor (and <use> could pull other drawings).
		// No <style> either: the core only writes style attributes, and a sheet would restyle the editor.
		FORBID_TAGS: ["a", "use", "style"],
		FORBID_ATTR: ["href", "xlink:href"],
	});
}
