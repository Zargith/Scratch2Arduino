import { describe, expect, it } from "vitest";

import diagramOfAllBlocks from "@/test/fixtures/all-blocks-wiring.svg?raw";

import { safeHtml, safeSvg } from "@/sanitize";

const parse = (html: string) => {
	const root = document.createElement("div");
	root.innerHTML = html;
	return root;
};

/** Each element with its attributes and their values (DOMPurify trims the values). */
const shape = (html: string) =>
	[...parse(html).querySelectorAll("*")].map(
		(element) =>
			`${element.tagName}${element
				.getAttributeNames()
				.sort()
				.map((name) => ` ${name}=${element.getAttribute(name)?.trim()}`)
				.join("")}`
	);

describe("safeHtml links (audit #311)", () => {
	it("drops the href of a link to another site, keeps fragments and pages of the docs", () => {
		const root = parse(
			safeHtml(
				'<a id="a" href="https://example.org/" target="_blank">x</a><a id="b" href="//example.org/">x</a><a id="c" href="file:///etc/hosts">x</a>' +
					'<a id="d" href="javascript:alert(1)">x</a><a id="e" href="02-traffic-light.md#wiring">x</a><a id="f" href="#top">x</a>'
			)
		);
		const href = (id: string) => root.querySelector(`#${id}`)?.getAttribute("href");
		for (const id of ["a", "b", "c", "d"]) expect(href(id), id).toBeNull();
		expect(root.querySelector("#a")?.hasAttribute("target")).toBe(false);
		expect(href("e")).toBe("02-traffic-light.md#wiring");
		// A scheme hidden by a tab or a newline, an upper case one, a Windows share, an image map.
		const hidden = parse(safeHtml('<a id="g" href="ht&#9;tps://example.org">x</a><a id="h" href="HTTPS://example.org">x</a><a id="i" href="\\\\host\\share">x</a>'));
		for (const id of ["g", "h", "i"]) expect(hidden.querySelector(`#${id}`)?.getAttribute("href"), id).toBeNull();
		expect(safeHtml('<img src="data:image/png;base64,AAAA" usemap="#m"><map name="m"><area href="https://example.org"></map>')).not.toContain("area");
		expect(href("f")).toBe("#top");
	});
});

describe("safeHtml", () => {
	it("keeps the documentation markup: headings, links, pictures, tables, code", () => {
		const html =
			'<h2>Blink</h2><p><a href="02-traffic-light.md#wiring">next</a> <img src="data:image/png;base64,AAAA" alt="LED"></p>' +
			"<table><thead><tr><th>Pin</th></tr></thead><tbody><tr><td>13</td></tr></tbody></table><pre><code>delay(500);</code></pre>";

		expect(safeHtml(html)).toBe(html);
	});

	it("removes scripts, event handlers and javascript: links", () => {
		const root = parse(
			safeHtml('<p onclick="alert(1)">a</p><script>alert(2)</script><img src="x" onerror="alert(3)"><a href="javascript:alert(4)">b</a>')
		);

		expect(root.querySelector("script")).toBeNull();
		expect(root.querySelector("[onclick], [onerror]")).toBeNull();
		expect(root.querySelector("a")?.getAttribute("href")).toBeNull();
		expect(root.textContent).toBe("ab");
	});

	it("removes iframes, forms and inline SVG from the documentation", () => {
		const root = parse(
			safeHtml(
				'<iframe src="https://example.com"></iframe><form action="x"><input></form><svg><circle/></svg>' +
					'<style>*{display:none}</style><object data="x"></object><embed src="x">'
			)
		);

		expect(root.querySelector("iframe, form, input, svg, style, object, embed")).toBeNull();
	});
});

describe("safeSvg", () => {
	const diagram =
		'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 10 10" font-family="DejaVu Sans"><defs><radialGradient id="glow"><stop offset="0" stop-color="#fff" stop-opacity="1"></stop></radialGradient></defs>' +
		'<g data-part="servo|9"><circle data-sim="halo" style="color:#E53935" opacity="0" cx="1" cy="2" r="3"></circle>' +
		'<polyline data-sim="arm" data-cx="40" data-cy="45" points="0,0 1,1" stroke="#000" stroke-linecap="round" transform="rotate(90 40 45)"></polyline>' +
		'<text data-sim="line" data-row="1" font-size="8" text-anchor="middle" xml:space="preserve">Hi</text></g></svg>';

	it("keeps every element and attribute the simulator draws and animates", () => {
		const root = parse(safeSvg(diagram));

		expect(root.querySelectorAll("*")).toHaveLength(parse(diagram).querySelectorAll("*").length);
		expect(root.querySelector('[data-part="servo|9"] [data-sim="arm"]')?.getAttribute("data-cx")).toBe("40");
		expect(root.querySelector('[data-sim="halo"]')?.getAttribute("style")).toBe("color:#E53935");
		expect(root.querySelector('[data-sim="line"]')?.getAttribute("data-row")).toBe("1");
		expect(root.querySelector("radialGradient")?.id).toBe("glow");
	});

	it("keeps a whole diagram drawn by the core (emboite-cli wiring examples/projects/all-blocks --svg)", () => {
		expect(shape(safeSvg(diagramOfAllBlocks))).toEqual(shape(diagramOfAllBlocks));
	});

	it("removes style sheets and <use> from the drawing", () => {
		const root = parse(safeSvg('<svg xmlns="http://www.w3.org/2000/svg"><style>*{display:none}</style><use href="#x"></use><rect></rect></svg>'));

		expect(root.querySelector("style, use")).toBeNull();
		expect(root.querySelector("rect")).not.toBeNull();
	});

	it("removes scripts, event handlers, foreign HTML and links out of the drawing", () => {
		const root = parse(
			safeSvg(
				'<svg xmlns="http://www.w3.org/2000/svg"><script>alert(1)</script><rect onload="alert(2)" width="1"></rect>' +
					'<foreignObject><img src="x" onerror="alert(3)"></foreignObject><a href="javascript:alert(4)"><text>t</text></a></svg>'
			)
		);

		expect(root.querySelector("script, foreignObject, img")).toBeNull();
		expect(root.querySelector("[onload], [onerror]")).toBeNull();
		expect(root.querySelector("[href]")).toBeNull();
		expect(root.querySelector("rect")?.getAttribute("width")).toBe("1");
	});
});
