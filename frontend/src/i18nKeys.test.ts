import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";

import { describe, expect, it } from "vitest";

// Keys built at run time (for example `t(\`live.${name}\`)`) are not found as text in the sources:
// list them here so that the test below does not report them as unused.
const DYNAMIC_KEYS: readonly string[] = [];

// __dirname, not import.meta.url: under jsdom the module URL is not a file: URL.
const SRC = __dirname;
const I18N = join(SRC, "i18n.ts");

function sourceFiles(dir: string): string[] {
	return readdirSync(dir, { withFileTypes: true }).flatMap((entry) => {
		const path = join(dir, entry.name);
		if (entry.isDirectory()) return sourceFiles(path);
		return /\.(ts|tsx)$/.test(entry.name) && !/\.test\.(ts|tsx)$/.test(entry.name) ? [path] : [];
	});
}

function keysOf(dictionary: string): string[] {
	return [...dictionary.matchAll(/^\t"([^"]+)":/gm)].map((match) => match[1]);
}

describe("translation keys (audit #331)", () => {
	const i18n = readFileSync(I18N, "utf8");
	const englishStart = i18n.indexOf("const en:");
	const french = keysOf(i18n.slice(0, englishStart));
	const english = keysOf(i18n.slice(englishStart));

	it("exist in both languages", () => {
		expect(englishStart).toBeGreaterThan(0);
		expect(french.length).toBeGreaterThan(0);
		expect([...english].sort()).toEqual([...french].sort());
	});

	it("are all used by the editor, or listed as built at run time", () => {
		const sources = sourceFiles(SRC)
			.filter((file) => file !== I18N)
			.map((file) => readFileSync(file, "utf8"))
			.join("\n");
		const unused = french.filter((key) => !DYNAMIC_KEYS.includes(key) && !sources.includes(`"${key}"`));
		expect(unused).toEqual([]);
	});
});
