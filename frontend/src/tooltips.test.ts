// Every button that shows only an icon says what it does on hover.
import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";

import { expect, test } from "vitest";

const sources = (readdirSync(__dirname, { recursive: true }) as string[]).filter(
	(file) => file.endsWith(".tsx") && !file.includes(".test.") && !file.startsWith("test")
);

test("every icon-only button is wrapped in a tooltip", () => {
	const bare = sources.flatMap((file) => {
		const lines = readFileSync(join(__dirname, file), "utf8").split("\n");
		return lines.flatMap((line, index) => {
			if (!/<(ActionIcon|CloseButton)(\s|$)/.test(line)) return [];
			return /<(Tooltip|Menu\.Target)\b/.test(lines[index - 1]) ? [] : [`${file}:${index + 1}`];
		});
	});
	expect(bare).toEqual([]);
});
