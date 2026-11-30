import { createHash } from "node:crypto";

/**
 * Content-Security-Policy of the bundled page (audit #177), added at build time once every script
 * is inlined (vite-plugin-singlefile): only these exact scripts may run, by their SHA-256 hash, so
 * HTML injected by mistake (a project name shown as HTML, a broken sanitizer) cannot run code and
 * reach the bridge. Styles stay inline (Blockly, Mantine and React set them at run time). The host's
 * own scripts (the bridge functions, the answers) are added by the webview and are not concerned.
 */
const directives = (scriptHashes: string[]) =>
	[
		"default-src 'none'",
		`script-src ${scriptHashes.join(" ")}`,
		"style-src 'self' 'unsafe-inline'",
		// scratch-blocks icons next to index.html (file://), PNG and SVG pictures as data: URLs.
		"img-src 'self' file: data:",
		"font-src 'self' file: data:",
		// The update check (src/updates.ts).
		"connect-src https://api.github.com",
		"object-src 'none'",
		"base-uri 'none'",
		"form-action 'none'",
	].join("; ") + ";";

const scriptPattern = /<script\b([^>]*)>([\s\S]*?)<\/script>/g;

function hashOf(script: string): string {
	return `'sha256-${createHash("sha256").update(script, "utf8").digest("base64")}'`;
}

/** `html` with a policy allowing only its inline scripts. Throws on a script loaded from a file. */
export function withContentSecurityPolicy(html: string): string {
	const hashes: string[] = [];
	for (const [, attributes, body] of html.matchAll(scriptPattern)) {
		if (/\bsrc\s*=/.test(attributes)) {
			throw new Error("Content-Security-Policy: every script must be inline (vite-plugin-singlefile)");
		}
		hashes.push(hashOf(body));
	}
	const meta = `<meta http-equiv="Content-Security-Policy" content="${directives(hashes)}" />`;
	if (!html.includes("<head>")) throw new Error("Content-Security-Policy: the page has no <head>");
	return html.replace("<head>", () => `<head>${meta}`);
}
