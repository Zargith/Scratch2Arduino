import { cpSync } from "node:fs";
import { resolve } from "node:path";
import { fileURLToPath } from "node:url";

import react from "@vitejs/plugin-react";
import { defineConfig, type Plugin } from "vitest/config";
import { viteSingleFile } from "vite-plugin-singlefile";

import { withContentSecurityPolicy } from "./src/csp";

const root = fileURLToPath(new URL(".", import.meta.url));

/** scratch-blocks loads its icons from `pathToMedia`: ship them next to index.html. */
function scratchBlocksMedia(): Plugin {
	let outDir = `${root}dist`;
	return {
		name: "emb-scratch-blocks-media",
		apply: "build",
		configResolved(config) {
			outDir = resolve(config.root, config.build.outDir);
		},
		closeBundle() {
			cpSync(`${root}node_modules/scratch-blocks/media`, `${outDir}/media`, { recursive: true });
		},
	};
}

/** The fonts and icons are inlined in index.html: their licences go beside it, in every package. */
function thirdPartyLicences(): Plugin {
	const files = ["fonts/LICENSE-cascadia-mono.txt", "fonts/LICENSE-onest.txt", "LICENSE-phosphor-icons.txt"];
	let outDir = `${root}dist`;
	return {
		name: "emb-third-party-licences",
		apply: "build",
		configResolved(config) {
			outDir = resolve(config.root, config.build.outDir);
		},
		closeBundle() {
			for (const file of files) cpSync(`${root}src/theme/${file}`, `${outDir}/licenses/${file.split("/").pop()}`);
		},
	};
}

/** Adds the Content-Security-Policy once vite-plugin-singlefile has inlined the scripts (audit #177). */
function contentSecurityPolicy(): Plugin {
	return {
		name: "emb-content-security-policy",
		apply: "build",
		enforce: "post",
		generateBundle: {
			order: "post",
			handler(_options, bundle) {
				const page = bundle["index.html"];
				if (page?.type !== "asset" || typeof page.source !== "string") {
					this.error("index.html is missing from the bundle");
				}
				page.source = withContentSecurityPolicy(page.source);
			},
		},
	};
}

// The native host loads dist/index.html from disk (file://), where ES module scripts are
// blocked by some engines: everything is inlined into a single HTML file.
export default defineConfig({
	base: "./",
	plugins: [react(), viteSingleFile(), contentSecurityPolicy(), scratchBlocksMedia(), thirdPartyLicences()],
	resolve: {
		alias: [
			{ find: "@", replacement: `${root}src` },
			// One Blockly for the editor and its plugins: the copy inside scratch-blocks (src/blocklyShared.ts).
			{ find: /^blockly(\/core)?$/, replacement: `${root}src/blocklyShared.ts` },
			// Its TypeScript sources (shipped with it): its built file require()s Blockly, which no alias reaches.
			{ find: /^@blockly\/keyboard-navigation$/, replacement: `${root}node_modules/@blockly/keyboard-navigation/src/index.ts` },
		],
	},
	server: { fs: { allow: [`${root}..`] } },
	publicDir: false,
	build: { outDir: "dist", emptyOutDir: true, chunkSizeWarningLimit: 8000 },
	test: {
		environment: "jsdom",
		include: ["src/**/*.test.ts", "src/**/*.test.tsx"],
		setupFiles: ["src/test/setup.ts"],
		// Through vite, not Node: its "blockly" imports must reach scratch-blocks' copy (alias above).
		server: { deps: { inline: ["@blockly/keyboard-navigation"] } },
		// Above waitUntil's 20 s (src/test/app.tsx), so a stuck test says what it was waiting for.
		testTimeout: 30_000,
	},
});
