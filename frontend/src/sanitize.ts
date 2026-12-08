// HTML and SVG inserted with dangerouslySetInnerHTML go through DOMPurify first. Today both come
// from us (the bundled documentation, the diagram drawn by the core with its texts escaped), but a
// later bug letting a project or library string through would otherwise reach the page as markup,
// and from there the bridge (files, uploads). The Content-Security-Policy is the second line.
import DOMPurify from "dompurify";

/** The documentation page made by marked: plain HTML, no SVG, MathML, forms or frames. */
export function safeHtml(html: string): string {
	return DOMPurify.sanitize(html, {
		USE_PROFILES: { html: true },
		FORBID_TAGS: ["form", "input", "button", "select", "textarea", "style"],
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
