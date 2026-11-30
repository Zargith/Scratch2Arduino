import { createHash } from "node:crypto";

import { describe, expect, it } from "vitest";

import { withContentSecurityPolicy } from "./csp";

const page = (body: string) => `<!doctype html><html><head><meta charset="UTF-8" /><title>S2A</title></head><body>${body}</body></html>`;
const sha = (text: string) => `'sha256-${createHash("sha256").update(text, "utf8").digest("base64")}'`;

function policyOf(html: string): string {
	const match = /<meta http-equiv="Content-Security-Policy" content="([^"]*)"/.exec(html);
	if (!match) throw new Error("no policy");
	return match[1];
}

describe("withContentSecurityPolicy (audit #177)", () => {
	it("allows only the inline scripts of the bundle, by their hash", () => {
		const html = withContentSecurityPolicy(page(`<script type="module" crossorigin>var a=1;</script><script>b()</script>`));
		const policy = policyOf(html);
		expect(policy).toContain(`script-src ${sha("var a=1;")} ${sha("b()")};`);
		expect(policy).not.toContain("unsafe-inline' 'sha");
		expect(policy).not.toMatch(/script-src[^;]*unsafe/);
	});

	it("blocks plugins, frames, forms and other origins, but lets the update check reach GitHub", () => {
		const policy = policyOf(withContentSecurityPolicy(page("<script>x</script>")));
		expect(policy).toContain("default-src 'none'");
		expect(policy).toContain("object-src 'none'");
		expect(policy).toContain("base-uri 'none'");
		expect(policy).toContain("form-action 'none'");
		expect(policy).toContain("connect-src https://api.github.com");
		expect(policy).toContain("img-src 'self' file: data:");
	});

	it("puts the policy first in the head, before any script", () => {
		const html = withContentSecurityPolicy(page("<script>x</script>"));
		expect(html.indexOf("Content-Security-Policy")).toBeLessThan(html.indexOf("<script"));
		expect(html.indexOf("<head>")).toBeLessThan(html.indexOf("Content-Security-Policy"));
	});

	it("refuses a page whose scripts load from a file: the hash would not cover them", () => {
		expect(() => withContentSecurityPolicy(page(`<script src="./main.js"></script>`))).toThrow(/inline/);
	});
});
