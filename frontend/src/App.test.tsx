import { readFileSync } from "node:fs";
import { resolve } from "node:path";

import { EditorView } from "@codemirror/view";
import { act } from "react";
import { afterEach, describe, expect, it } from "vitest";

import type { Language } from "@/catalog";
import type { Project } from "@/project/convert";
import { defaultHost, installHost, mountApp, startupProject, waitUntil, type MountedApp } from "@/test/app";

let mounted: MountedApp | null = null;
afterEach(async () => {
	await mounted?.unmount();
	mounted = null;
});

describe("application start-up", () => {
	// Regression: a project with variables and functions, given at start-up (double-clicked
	// file), made Blockly fail while building the palette and left a blank window.
	it("opens a project with variables and functions without stopping", async () => {
		const project = JSON.parse(readFileSync(resolve(__dirname, "../../examples/projects/all-blocks/project.json"), "utf8"));
		expect(project.functions?.length).toBeGreaterThan(0);
		installHost({ ...defaultHost(), s2a_startup_project: startupProject(project) });

		mounted = await mountApp();
		await waitUntil(() => (mounted!.workspace()?.getAllBlocks(false).length ?? 0) > 10);
		expect(mounted.errors).toEqual([]);
		expect(mounted.container.innerHTML).not.toBe("");
	}, 60_000);

	it("names the zoom buttons and the bin of the block editor on hover", async () => {
		installHost(defaultHost());
		mounted = await mountApp();
		const title = (name: string) => mounted!.container.querySelector(`.blockly${name} > title`)?.textContent;
		await waitUntil(() => title("Trash") !== undefined, "the editor");
		expect(["ZoomIn", "ZoomOut", "ZoomReset", "Trash"].map(title)).toEqual(["Zoomer", "Dézoomer", "Taille normale", "Poubelle"]);
	}, 60_000);

	it("names the close cross of a window on hover", async () => {
		installHost(defaultHost());
		mounted = await mountApp();
		const settings = () => document.querySelector<HTMLElement>('button[aria-label="Paramètres"]');
		await waitUntil(() => settings() !== null, "the toolbar");
		await act(async () => settings()!.click());
		await waitUntil(() => document.querySelector('button[title="Fermer"]') !== null, "the named cross");
	}, 60_000);

	// Mac with an Apple chip without Rosetta (1.3.2): a notice with an install button at start-up.
	it("offers to install Rosetta when the Mac needs it", async () => {
		const installed: string[] = [];
		installHost({
			...defaultHost(),
			s2a_rosetta_state: async () => ({ missing: true, message: "Ce Mac a besoin de Rosetta." }),
			s2a_rosetta_install: async (language: Language) => {
				installed.push(language);
				return { ok: true, message: "Rosetta est installé." };
			},
		});
		mounted = await mountApp();
		await waitUntil(() => mounted!.text().includes("Ce Mac a besoin de Rosetta."));
		await mounted.click("Installer Rosetta");
		await waitUntil(() => installed.length > 0 && !mounted!.text().includes("Ce Mac a besoin de Rosetta."));
		expect(installed).toEqual(["fr"]);
	}, 60_000);

	// Issue #305: My blocks shown empty or partial are explained, in a notice that stays until closed
	// (a status message would be replaced by the next one).
	it("explains at start-up why My blocks cannot be shown, until the notice is closed", async () => {
		installHost({ ...defaultHost(), s2a_library_problem: async () => ({ message: "Tes blocs sont gardés." }) });
		mounted = await mountApp();
		await waitUntil(() => mounted!.text().includes("Tes blocs sont gardés."));
		await mounted.click("Fermer le message");
		await waitUntil(() => !mounted!.text().includes("Tes blocs sont gardés."));
		expect(mounted.errors).toEqual([]);
	}, 60_000);

	// A host without the call (older build) or a call that fails gives no notice and no error.
	it("shows no My blocks notice when the host cannot tell", async () => {
		let asked = 0;
		installHost({
			...defaultHost(),
			s2a_library_problem: async () => {
				asked += 1;
				throw new Error("no library");
			},
		});
		mounted = await mountApp();
		await waitUntil(() => asked > 0, "the library question");
		await waitUntil(() => mounted!.workspace() !== null, "the editor");
		expect(mounted.container.querySelector("#library-notice-title")).toBeNull();
		expect(mounted.errors).toEqual([]);
		await mounted.unmount();

		const host = defaultHost();
		delete host.s2a_library_problem;
		installHost(host);
		mounted = await mountApp();
		await waitUntil(() => mounted!.workspace() !== null, "the editor");
		expect(mounted.container.querySelector("#library-notice-title")).toBeNull();
		expect(mounted.errors).toEqual([]);
	}, 60_000);

	// Regression: what was typed in "My code" came back as the starter code after going to the
	// blocks (or to the other tab) and back, until the project was saved and opened again.
	it("keeps what was typed in My code when switching tabs and views", async () => {
		const project: Project = {
			format: "scratch2arduino-project",
			formatVersion: 2,
			name: "Mon code",
			board: "uno",
			variables: [],
			scripts: [{ x: 40, y: 40, blocks: [{ id: "mycode-start", type: "events_when_program_starts" }] }],
			userCode: { language: "python", code: "vitesse = 1\n" },
		};
		installHost({ ...defaultHost(), s2a_startup_project: startupProject(project) });
		mounted = await mountApp();
		const app = mounted;
		const mine = () => {
			const content = app.container.querySelector(".cm-content");
			return content ? EditorView.findFromDOM(content as HTMLElement) : null;
		};
		/** Opens "My code" (from the blocks or from the other tab) and waits for its editor. */
		const showMine = async () => {
			await app.click("Mon code");
			await waitUntil(() => mine() !== null);
		};
		await waitUntil(() => mounted!.workspace()?.getBlockById("mycode-start") != null);
		await app.click("Code");
		await showMine();
		expect(mine()?.state.doc.toString()).toBe("vitesse = 1\n");
		await act(async () => mine()?.dispatch({ changes: { from: 0, insert: "# à moi\n" } }));

		await app.click("Code des blocs");
		await showMine();
		expect(mine()?.state.doc.toString()).toBe("# à moi\nvitesse = 1\n");

		await app.click("Blocs");
		await waitUntil(() => mounted!.workspace()?.getBlockById("mycode-start") != null);
		await app.click("Code");
		await showMine();
		expect(mine()?.state.doc.toString()).toBe("# à moi\nvitesse = 1\n");
	}, 60_000);
});
