// Audit #321 and #322: errors told in words, no silent fallback, no view change when a step failed.
import { act } from "react";
import { afterEach, describe, expect, it, vi } from "vitest";

import { translate } from "@/i18n";
import { defaultHost, installHost, mountApp, waitUntil, type MountedApp } from "@/test/app";

let mounted: MountedApp | null = null;
afterEach(async () => {
	await mounted?.unmount();
	mounted = null;
	vi.restoreAllMocks();
});

describe("App error messages", () => {
	it("tells a promise nobody caught instead of leaving it silent", async () => {
		installHost(defaultHost());
		mounted = await mountApp();
		await waitUntil(() => document.querySelector("[role=application], .blocklySvg") !== null || mounted!.workspace() !== null);

		await act(async () => {
			const event = Object.assign(new Event("unhandledrejection", { cancelable: true }), {
				reason: new TypeError("Cannot read properties of undefined"),
			});
			window.dispatchEvent(event);
		});

		expect(["fr", "en"].some((language) => mounted!.text().includes(translate(language as "fr" | "en", "status.unexpected")))).toBe(true);
		expect(mounted.text()).not.toContain("TypeError");
	}, 60_000);

	it("says that the saved blocks could not be read, not an empty library", async () => {
		installHost({
			...defaultHost(),
			// Not a first start (it would open the tutorial and replace the status).
			emb_recent: async () => [{ path: "/projets/a.emboite", name: "a" }],
			emb_library: async () => {
				throw "Le fichier est abîmé.";
			},
		});
		mounted = await mountApp();

		// The first render speaks the browser's language, before the settings arrive: fr or en.
		const shown = () =>
			(["fr", "en"] as const).some((language) =>
				mounted?.text().includes(translate(language, "status.library_unread", { message: "Le fichier est abîmé." }))
			);
		await waitUntil(shown, "the message");
	}, 60_000);

	it("keeps the blocks view and tells why when the code cannot be made", async () => {
		installHost({
			...defaultHost(),
			emb_generate: async () => {
				throw "Un bloc est incomplet.";
			},
		});
		mounted = await mountApp();
		await mounted.click(translate("fr", "view.code"));

		await waitUntil(() => mounted!.text().includes("Un bloc est incomplet."), "the reason");
		// Still on the blocks: the code view would have shown an empty page.
		expect(mounted.workspace()).not.toBeNull();
		for (const language of ["fr", "en"] as const) {
			expect(document.querySelector(`input[aria-label="${translate(language, "program.expert")}"]`)).toBeNull();
		}
	}, 60_000);
});
