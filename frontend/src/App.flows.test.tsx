// Flows of the whole editor (audit #201): rules of the project that only show with App mounted.
import { act } from "react";
import * as Blockly from "scratch-blocks";
import { afterEach, describe, expect, it, vi } from "vitest";

import type { HostFunctions, Outcome } from "@/bridge";
import type { Project } from "@/project/convert";
import { CREATE_FUNCTION_CALLBACK } from "@/blocks/definitions";
import { functionParameters } from "@/blocks/functions";
import { defaultHost, installHost, mountApp, startupProject, waitUntil, type MountedApp } from "@/test/app";
import { translate, type MessageKey } from "@/i18n";
import { button, input, typeInto } from "@/test/render";

const t = (key: MessageKey) => translate("fr", key);

const project = (name: string, ...blocks: Project["scripts"][number]["blocks"]): Project => ({
	format: "scratch2arduino-project",
	formatVersion: 2,
	name,
	board: "uno",
	variables: [],
	scripts: [{ x: 40, y: 40, blocks: [{ id: "start", type: "events_when_program_starts" }, ...blocks] }],
});

/** Titles the editor gave the window: "test.emboite - ..." once the start-up project is shown. */
function recordTitles(): { titles: string[]; emb_set_title: NonNullable<HostFunctions["emb_set_title"]> } {
	const titles: string[] = [];
	return { titles, emb_set_title: async (title: string) => void titles.push(title) };
}
/**
 * The start-up project (startupProject: /projets/test.emboite) is shown and its start-up checks are over:
 * after showOpened the start-up chain (App.tsx) only waits on promises, which settle before React
 * commits the new title. Holds as long as the host answers of that chain do not wait on a timer.
 */
const startupDone = (titles: string[]) => () => titles.some((title) => title.startsWith("test.emboite"));

let mounted: MountedApp | null = null;
afterEach(async () => {
	await mounted?.unmount();
	mounted = null;
	vi.restoreAllMocks();
});

describe("App flows", () => {
	it("shows a message, not a broken editor, when the host sends a damaged project", async () => {
		installHost({
			...defaultHost(),
			emb_startup_project: async () => ({ path: "/projets/test.emboite", project: { format: "autre" } }) as never,
		});

		mounted = await mountApp();
		// The start-up chain keeps the language of the first render (before the settings): fr or en.
		const shown = () => ["fr", "en"].some((language) => mounted?.text().includes(translate(language as "fr" | "en", "status.host_answer")));
		await waitUntil(shown, "the message about the answer");

		expect(mounted.text()).toContain("emb_startup_project");
		expect(mounted.errors).toEqual([]);
	});

	it("opens a project the system hands over while the editor runs (audit #309)", async () => {
		let calls = 0;
		installHost({
			...defaultHost(),
			emb_startup_project: async (language) => (calls++ === 0 ? null : startupProject(project("Donné", { id: "rep", type: "control_repeat" }))(language)),
		});
		mounted = await mountApp();
		await waitUntil(() => calls >= 1, "the first start-up question");

		window.dispatchEvent(new Event("emb-open-file"));

		await waitUntil(() => calls >= 2, "the second question, asked by the event");
		expect(mounted.errors).toEqual([]);
	});

	// CLAUDE.md: "The interface must not throw errors when the user is building his project, but
	// only when the user is trying to build/run it."
	it("says nothing about a broken program until Check, then shows the faulty block", async () => {
		const builds: Parameters<HostFunctions["emb_build"]>[] = [];
		const outcome: Outcome = { ok: false, message: "Le bloc \"répéter\" est vide.", blockIds: ["rep"] };
		const shown = recordTitles();
		installHost({
			...defaultHost(),
			emb_set_title: shown.emb_set_title,
			emb_startup_project: startupProject(project("Cassé", { id: "rep", type: "control_repeat" })),
			emb_build: async (...args: Parameters<HostFunctions["emb_build"]>) => {
				builds.push(args);
				return outcome;
			},
		});
		const highlighted = vi.spyOn(Blockly.WorkspaceSvg.prototype, "highlightBlock");
		mounted = await mountApp();
		await waitUntil(() => mounted!.workspace()?.getBlockById("rep") != null);
		await waitUntil(startupDone(shown.titles), "the project shown");

		expect(builds).toHaveLength(0);
		expect(mounted.text()).not.toContain(outcome.message);
		expect(highlighted.mock.calls.filter(([id]) => id === "rep")).toHaveLength(0);

		await mounted.click("Vérifier");
		await waitUntil(() => mounted!.text().includes(outcome.message));
		expect(builds).toHaveLength(1);
		expect(highlighted).toHaveBeenCalledWith("rep", true);

		// Audit #324: the faulty block can be reached without a mouse.
		await act(async () => button(t("status.show_block"))!.click());
		expect(Blockly.getFocusManager().getFocusedNode()).toBe(mounted.workspace()!.getBlockById("rep"));
		expect(mounted.errors).toEqual([]);
	}, 60_000);

	it("moves through the blocks with the arrows and shows the keys with /", async () => {
		// Audit #324: the block area can be used without a mouse (@blockly/keyboard-navigation).
		const shown = recordTitles();
		installHost({
			...defaultHost(),
			emb_set_title: shown.emb_set_title,
			emb_startup_project: startupProject(project("Clavier", { id: "led", type: "pins_builtin_led", fields: { STATE: "ON" } })),
		});
		mounted = await mountApp();
		await waitUntil(startupDone(shown.titles), "the project shown");
		const workspace = mounted.workspace()!;
		const focus = Blockly.getFocusManager();
		await act(async () => focus.focusNode(workspace.getBlockById("start")!));
		const press = (key: string, keyCode: number) =>
			act(async () => {
				const target = document.activeElement ?? document.body;
				target.dispatchEvent(new KeyboardEvent("keydown", { key, keyCode, bubbles: true, cancelable: true }));
			});

		await press("ArrowDown", 40);
		expect(focus.getFocusedNode()).toBe(workspace.getBlockById("led"));

		// Our help, in the user's language, not the plugin's English list: also after the editors
		// of the tests above were removed (each new editor puts it back).
		await press("/", 191);
		const help = () => document.querySelector("[role=dialog]")?.textContent?.includes(t("keys.title")) === true;
		await waitUntil(help, "the keys help");
		await press("Escape", 27);
		await waitUntil(() => !help(), "the keys help closed");
		expect(mounted.errors).toEqual([]);
	}, 60_000);

	it("copies and pastes the chosen block with Ctrl+C and Ctrl+V pressed outside the blocks", async () => {
		// The keyboard navigation replaces Blockly's copy and paste: the keys pressed while the page
		// has the focus (often the case in the application window) must still reach the block.
		const shown = recordTitles();
		installHost({
			...defaultHost(),
			emb_set_title: shown.emb_set_title,
			emb_startup_project: startupProject(project("Copie", { id: "led", type: "pins_builtin_led", fields: { STATE: "ON" } })),
		});
		mounted = await mountApp();
		await waitUntil(startupDone(shown.titles), "the project shown");
		const workspace = mounted.workspace()!;
		const leds = () => workspace.getAllBlocks(false).filter((block) => block.type === "pins_builtin_led").length;
		await act(async () => Blockly.getFocusManager().focusNode(workspace.getBlockById("led")!));
		const ctrl = (key: string, keyCode: number) =>
			act(async () => {
				document.body.dispatchEvent(new KeyboardEvent("keydown", { key, keyCode, ctrlKey: true, bubbles: true, cancelable: true }));
			});

		await ctrl("c", 67);
		await ctrl("v", 86);

		await waitUntil(() => leds() === 2, "the pasted block");
		expect(mounted.errors).toEqual([]);
	}, 60_000);

	it("offers the project that was not saved at start-up and brings it back", async () => {
		installHost({
			...defaultHost(),
			emb_autosaved: async () => ({
				project: project("Robot perdu", { id: "led", type: "pins_builtin_led", fields: { STATE: "ON" } }),
				path: "",
				savedAt: 1_764_000_000,
			}),
		});
		mounted = await mountApp();
		await waitUntil(() => mounted!.text().includes("Robot perdu"));
		await mounted.click("Récupérer");
		await waitUntil(() => mounted!.workspace()?.getBlockById("led") != null);
		expect(mounted.text()).toContain("Robot perdu");
		expect(mounted.errors).toEqual([]);
	}, 60_000);

	// Audit #188: a project this version cannot read entirely opens only once the user accepted.
	const lostCopy = async () => ({ project: project("Copie gardée"), path: "", savedAt: 1_764_000_000 });
	/** The question was asked, in the system language (the host's language arrives later at start-up). */
	const expectNewerQuestion = (confirm: { mock: { calls: unknown[][] } }) =>
		expect([translate("fr", "confirm.newer_project"), translate("en", "confirm.newer_project")]).toContain(confirm.mock.calls[0]?.[0]);

	it("opens a project from a newer version once the user accepts that part of it may be lost", async () => {
		const confirm = vi.spyOn(window, "confirm").mockReturnValue(true);
		const openAnyway = vi.fn(async () => ({
			path: "/projets/futur.emboite",
			name: "/projets/futur.emboite",
			project: project("Futur", { id: "future-led", type: "pins_builtin_led", fields: { STATE: "ON" } }),
		}));
		installHost({
			...defaultHost(),
			emb_startup_project: async () => ({ newer: true, name: "/projets/futur.emboite" }),
			emb_open_anyway: openAnyway,
		});
		mounted = await mountApp();
		await waitUntil(() => mounted!.workspace()?.getBlockById("future-led") != null, "the project opened anyway");
		expectNewerQuestion(confirm);
		expect(openAnyway).toHaveBeenCalledTimes(1);
	}, 60_000);

	it("keeps the current project when the user refuses a project from a newer version", async () => {
		const confirm = vi.spyOn(window, "confirm").mockReturnValue(false);
		const openAnyway = vi.fn();
		installHost({
			...defaultHost(),
			emb_autosaved: lostCopy,
			emb_startup_project: async () => ({ newer: true, name: "/projets/futur.emboite" }),
			emb_open_anyway: openAnyway,
		});
		mounted = await mountApp();
		// Nothing was opened, so the autosave is offered (it is not, over an opened project).
		await waitUntil(() => mounted!.text().includes("Copie gardée"), "the autosave offered");
		expectNewerQuestion(confirm);
		expect(openAnyway).not.toHaveBeenCalled();
	}, 60_000);

	it("still offers the autosave when a project from a newer version cannot be opened after all", async () => {
		vi.spyOn(window, "confirm").mockReturnValue(true);
		installHost({
			...defaultHost(),
			emb_autosaved: lostCopy,
			emb_startup_project: async () => ({ newer: true, name: "/projets/futur.emboite" }),
			emb_open_anyway: async () => {
				throw new Error("illisible");
			},
		});
		mounted = await mountApp();
		await waitUntil(() => mounted!.text().includes("Copie gardée"), "the autosave offered");
	}, 60_000);

	it("asks before showing a project with blocks this version does not know", async () => {
		const confirm = vi.spyOn(window, "confirm").mockReturnValue(false);
		installHost({
			...defaultHost(),
			emb_autosaved: lostCopy,
			emb_startup_project: startupProject(
				project("Futur", { id: "known-led", type: "pins_builtin_led", fields: { STATE: "ON" } }, { id: "x", type: "block_from_the_future" })
			),
		});
		mounted = await mountApp();
		await waitUntil(() => mounted!.text().includes("Copie gardée"), "the autosave offered");
		expectNewerQuestion(confirm);
		expect(mounted.workspace()?.getBlockById("known-led")).toBeFalsy();
	}, 60_000);

	it("does not offer the autosave over a project given at start-up", async () => {
		// Audit #170: a save would have replaced the project just opened with the old copy.
		const shown = recordTitles();
		installHost({
			...defaultHost(),
			emb_set_title: shown.emb_set_title,
			emb_autosaved: async () => ({ project: project("Vieille copie"), path: "", savedAt: 1_764_000_000 }),
			emb_startup_project: startupProject(project("Ouvert", { id: "opened-led", type: "pins_builtin_led", fields: { STATE: "ON" } })),
		});
		mounted = await mountApp();
		await waitUntil(() => mounted!.workspace()?.getBlockById("opened-led") != null, "the opened project");
		await waitUntil(startupDone(shown.titles), "the project shown");
		expect(mounted.text()).not.toContain("Vieille copie");
	}, 60_000);

	it("asks before Open replaces unsaved changes, and keeps them when the answer is no", async () => {
		// Audit #283: the toolbar Open replaced a changed project without asking.
		const shown = recordTitles();
		const other = project("Autre", { id: "other-led", type: "pins_builtin_led", fields: { STATE: "OFF" } });
		const open = vi.fn(async () => ({ path: "/projets/autre.emboite", name: "/projets/autre.emboite", project: other }));
		installHost({
			...defaultHost(),
			emb_set_title: shown.emb_set_title,
			emb_open: open,
			emb_startup_project: startupProject(project("Mien", { id: "mine-led", type: "pins_builtin_led", fields: { STATE: "ON" } })),
		});
		mounted = await mountApp();
		await waitUntil(startupDone(shown.titles), "the project shown");
		const workspace = mounted.workspace()!;
		await act(async () => {
			const block = workspace.newBlock("pins_builtin_led") as Blockly.BlockSvg;
			block.initSvg();
			block.render();
		});
		await waitUntil(() => shown.titles.some((title) => title.startsWith("* ")), "the project marked as changed");

		const confirm = vi.spyOn(window, "confirm").mockReturnValue(false);
		await act(async () => button(t("toolbar.open"))!.click());
		expect([translate("fr", "confirm.open"), translate("en", "confirm.open")]).toContain(confirm.mock.calls[0]?.[0]);
		expect(open).not.toHaveBeenCalled();
		expect(workspace.getBlockById("mine-led")).toBeTruthy();

		confirm.mockReturnValue(true);
		await act(async () => button(t("toolbar.open"))!.click());
		await waitUntil(() => mounted!.workspace()?.getBlockById("other-led") != null, "the other project");
	}, 60_000);

	it("tells that an opened project brings code (audit #312)", async () => {
		const shown = recordTitles();
		const shared = { ...project("Partage"), formatVersion: 2, userCode: { language: "cpp", code: "void f() {}\n" } } as unknown as Project;
		const open = vi.fn(async () => ({ path: "/projets/partage.emboite", name: "partage.emboite", project: shared }));
		installHost({
			...defaultHost(),
			emb_set_title: shown.emb_set_title,
			emb_open: open,
			emb_startup_project: startupProject(project("Mien", { id: "mine-led", type: "pins_builtin_led", fields: { STATE: "ON" } })),
		});
		mounted = await mountApp();
		await waitUntil(startupDone(shown.titles), "the project shown");

		await act(async () => button(t("toolbar.open"))!.click());
		await waitUntil(() => open.mock.calls.length > 0, "the file asked for");
		await waitUntil(() => (mounted!.text() ?? "").includes(translate("fr", "status.opened_with_code", { path: "partage.emboite" })), "the code notice");
	}, 60_000);

	it("keeps the blocks of the project when the language of the host arrives as the editor is replaced", async () => {
		// Audit #320: the language switch saved the editor still on screen (the starter's) over the blocks of the project.
		const shown = recordTitles();
		let sayHello: () => void = () => undefined;
		const hello = new Promise<void>((resolve) => (sayHello = resolve));
		installHost({
			...defaultHost(),
			emb_set_title: shown.emb_set_title,
			emb_hello: async () => {
				await hello;
				// A few promise turns later: the project is chosen, its editor not yet mounted.
				for (let turn = 0; turn < 9; turn++) await Promise.resolve();
				return { language: "fr", version: "test" };
			},
			emb_startup_project: async () => {
				sayHello();
				return { path: "/projets/test.emboite", project: project("Mien", { id: "mine-led", type: "pins_builtin_led", fields: { STATE: "ON" } }) };
			},
		});
		mounted = await mountApp();
		await waitUntil(startupDone(shown.titles), "the project shown");
		await act(async () => new Promise((resolve) => setTimeout(resolve, 300)));

		expect(mounted.workspace()?.getBlockById("mine-led")).toBeTruthy();
	}, 60_000);

	it("keeps the project on screen when an opened file has blocks that cannot be shown", async () => {
		// Audit #320: the name, board and file of the new project were applied before its blocks failed.
		const shown = recordTitles();
		const damaged = { ...project("Abime"), functions: 5 } as unknown as Project; // read only when the blocks are built
		const open = vi.fn(async () => ({ path: "/projets/abime.emboite", name: "/projets/abime.emboite", project: damaged }));
		installHost({
			...defaultHost(),
			emb_set_title: shown.emb_set_title,
			emb_open: open,
			emb_startup_project: startupProject(project("Mien", { id: "mine-led", type: "pins_builtin_led", fields: { STATE: "ON" } })),
		});
		mounted = await mountApp();
		await waitUntil(startupDone(shown.titles), "the project shown");

		await act(async () => button(t("toolbar.open"))!.click());
		await waitUntil(() => open.mock.calls.length > 0, "the file asked for");
		await act(async () => new Promise((resolve) => setTimeout(resolve, 300))); // the render that would show the new name

		expect(mounted.workspace()?.getBlockById("mine-led")).toBeTruthy();
		expect(shown.titles.some((title) => title.includes("abime"))).toBe(false);
		expect(shown.titles.some((title) => title.includes("Abime"))).toBe(false);
	}, 60_000);

	it("creates a function from the palette with its inputs", async () => {
		installHost({ ...defaultHost(), emb_startup_project: startupProject(project("Fonctions", { id: "fn-led", type: "pins_builtin_led", fields: { STATE: "ON" } })) });
		mounted = await mountApp();
		await waitUntil(() => mounted!.workspace()?.getBlockById("fn-led") != null, "the project");
		const workspace = mounted.workspace()!;
		await act(async () => workspace.getButtonCallback(CREATE_FUNCTION_CALLBACK)?.(undefined as never));
		await waitUntil(() => input("Nom de la fonction") !== undefined, "the function window");
		typeInto(input("Nom de la fonction")!, "biper");
		await act(async () => button("Ajouter une entrée")!.click());
		typeInto(input("Entrée 1")!, "fois");
		await act(async () => button("Valider")!.click());
		await waitUntil(
			() => workspace.getVariableMap().getVariablesOfType("function").some((variable) => variable.getName() === "biper"),
			"the new function"
		);
		const biper = workspace.getVariableMap().getVariablesOfType("function").find((variable) => variable.getName() === "biper")!;
		expect(functionParameters(biper.getId())).toEqual(["fois"]);
		expect(mounted.errors).toEqual([]);
	}, 60_000);

	it("saves blocks to My blocks under the name typed", async () => {
		const added: Parameters<HostFunctions["emb_library_add"]>[] = [];
		installHost({
			...defaultHost(),
			emb_startup_project: startupProject(project("Groupe", { id: "group-led", type: "pins_builtin_led", fields: { STATE: "ON" } })),
			emb_library_add: async (...args: Parameters<HostFunctions["emb_library_add"]>) => {
				added.push(args);
				return { id: "g1", name: "Allumer", blocks: args[1] };
			},
		});
		mounted = await mountApp();
		await waitUntil(() => mounted!.workspace()?.getBlockById("group-led") != null, "the project");
		const block = mounted.workspace()!.getBlockById("group-led") as Blockly.BlockSvg;
		const item = Blockly.ContextMenuRegistry.registry.getItem("emb_save_to_library");
		expect(item).not.toBeNull();
		await act(async () => (item as unknown as { callback: (scope: { block: Blockly.BlockSvg }) => void }).callback({ block }));
		await waitUntil(() => document.querySelector<HTMLInputElement>("input[data-autofocus]") !== null, "the name prompt");
		typeInto(document.querySelector<HTMLInputElement>("input[data-autofocus]")!, "Allumer");
		await act(async () => button("Valider")!.click());
		await waitUntil(() => added.length > 0, "the group saved");
		expect(added[0]![0]).toBe("Allumer");
		expect(JSON.stringify(added[0]![1])).toContain("pins_builtin_led");
	}, 60_000);

	// Audit #201: the tutorial locks were tested on a bare workspace only (locks.test.ts), not
	// through the editor that receives them from the steps (App -> Editor lockedBlocks).
	it("locks the blocks of a passed tutorial step in the editor, and unlocks them on Back", async () => {
		installHost(defaultHost()); // nothing recent: the tutorials page opens with its Start button
		mounted = await mountApp();
		await mounted.click("Commencer");
		const next = async () => {
			await waitUntil(() => button("Suivant")?.disabled === false, "Next enabled");
			await act(async () => button("Suivant")!.click());
		};
		await next(); // welcome
		const start = () => mounted!.workspace()?.getBlockById("start") ?? null;
		await waitUntil(() => start() !== null, "the start block of the new project");
		expect(start()!.isDeletable()).toBe(true);

		await next(); // "the start block" step is done: its block is locked
		await waitUntil(() => !start()!.isDeletable(), "the start block locked");
		expect(start()!.isMovable()).toBe(false);
		expect(start()!.isEditable()).toBe(false);
		expect(mounted.text()).toContain(t("tour.locked"));

		await act(async () => button("Précédent")!.click());
		await waitUntil(() => start()!.isDeletable(), "the start block unlocked");
		expect(start()!.isMovable()).toBe(true);
		expect(mounted.text()).not.toContain(t("tour.locked"));
		expect(mounted.errors).toEqual([]);
	}, 60_000);

	// Audit #323: a board detection that fails at start-up (arduino-cli missing) must not greet the
	// child with an error before they did anything; the refresh button, a request, tells it.
	it("says nothing when the start-up board detection fails, and tells it on the refresh button", async () => {
		const failure = "arduino-cli est introuvable.";
		let detections = 0;
		const shown = recordTitles();
		installHost({
			...defaultHost(),
			emb_set_title: shown.emb_set_title,
			emb_ports: async () => {
				detections += 1;
				throw failure;
			},
		});
		mounted = await mountApp();
		await waitUntil(() => shown.titles.length > 0 && detections === 1, "the start-up detection");
		await act(async () => new Promise((done) => setTimeout(done, 50)));

		expect(mounted.text()).not.toContain(failure);

		await act(async () => button(t("port.refresh"))!.click());
		await waitUntil(() => mounted!.text().includes(failure), "the error after the refresh button");
		expect(detections).toBe(2);
		expect(mounted.errors).toEqual([]);
	}, 60_000);

	it("keeps the chosen port when a detection fails, and tells the error on the refresh button", async () => {
		// An error is not "no board": a passing arduino-cli failure must not forget the USB port.
		const uno = { address: "/dev/ttyACM0", label: "Arduino Uno", boardId: "uno" };
		const failure = "arduino-cli est introuvable.";
		let working = true;
		const shown = recordTitles();
		installHost({
			...defaultHost(),
			emb_set_title: shown.emb_set_title,
			emb_startup_project: startupProject(project("Ports")),
			emb_ports: async () => {
				if (working) return [uno];
				throw failure;
			},
		});
		mounted = await mountApp();
		await waitUntil(startupDone(shown.titles), "the project shown");
		await waitUntil(() => input(t("port.label"))?.value === uno.label, "the board found at start-up");

		working = false;
		await act(async () => button(t("port.refresh"))!.click());
		await waitUntil(() => mounted!.text().includes(failure), "the error after the refresh button");
		expect(input(t("port.label"))?.value).toBe(uno.label);
		expect(mounted.errors).toEqual([]);
	}, 60_000);

	it("goes back to the virtual board when a detection no longer finds the chosen board", async () => {
		const uno = { address: "/dev/ttyACM0", label: "Arduino Uno", boardId: "uno" };
		let plugged = true;
		const shown = recordTitles();
		installHost({
			...defaultHost(),
			emb_set_title: shown.emb_set_title,
			emb_startup_project: startupProject(project("Ports")),
			emb_ports: async () => (plugged ? [uno] : []),
		});
		mounted = await mountApp();
		await waitUntil(startupDone(shown.titles), "the project shown");
		await waitUntil(() => input(t("port.label"))?.value === uno.label, "the board found at start-up");

		plugged = false;
		await act(async () => button(t("port.refresh"))!.click());
		await waitUntil(() => input(t("port.label"))?.value === t("port.simulation"), "the unplugged board forgotten");
		expect(mounted.text()).toContain(translate("fr", "status.port_lost", { port: uno.address }));
		expect(mounted.errors).toEqual([]);
	}, 60_000);
});
