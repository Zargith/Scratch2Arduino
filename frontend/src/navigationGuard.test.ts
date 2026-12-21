import { afterEach, describe, expect, it } from "vitest";

import { installNavigationGuard } from "@/navigationGuard";

describe("navigation guard (audit #311)", () => {
	let stop: (() => void) | undefined;
	afterEach(() => {
		stop?.();
		document.body.innerHTML = "";
	});

	/** True when the page let the event do its default action. */
	const follows = (href: string, type: "click" | "auxclick") => {
		document.body.innerHTML = `<a id="link" href="${href}"><span id="inside">x</span></a>`;
		const event = new MouseEvent(type, { bubbles: true, cancelable: true });
		document.getElementById("inside")!.dispatchEvent(event);
		return !event.defaultPrevented;
	};

	it("stops a click or a middle click on a link to another site or file", () => {
		stop = installNavigationGuard();
		for (const type of ["click", "auxclick"] as const) {
			expect(follows("https://example.org/", type)).toBe(false);
			expect(follows("file:///etc/passwd", type)).toBe(false);
			expect(follows("page.md", type)).toBe(false);
		}
	});

	it("stops a link without an address and an image map area", () => {
		stop = installNavigationGuard();
		document.body.innerHTML = '<a id="bare">x</a><map><area id="zone" href="https://example.org/"></map>';
		for (const id of ["bare", "zone"]) {
			const event = new MouseEvent("click", { bubbles: true, cancelable: true });
			document.getElementById(id)!.dispatchEvent(event);
			expect(event.defaultPrevented, id).toBe(true);
		}
	});

	it("refuses what is dropped on the window", () => {
		stop = installNavigationGuard();
		for (const type of ["dragover", "drop"]) {
			const event = new Event(type, { bubbles: true, cancelable: true });
			document.body.dispatchEvent(event);
			expect(event.defaultPrevented, type).toBe(true);
		}
	});

	it("lets a link to a place of the page work", () => {
		stop = installNavigationGuard();
		expect(follows("#section", "click")).toBe(true);
	});

	it("leaves alone a click that the page already took", () => {
		stop = installNavigationGuard();
		document.body.innerHTML = '<a id="link" href="https://example.org/">x</a>';
		const event = new MouseEvent("click", { bubbles: true, cancelable: true });
		event.preventDefault();
		document.getElementById("link")!.dispatchEvent(event);
		expect(event.defaultPrevented).toBe(true); // nothing to add, and no error
	});
});
