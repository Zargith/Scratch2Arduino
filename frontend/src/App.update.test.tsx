// Updating with unsaved work, with the whole editor mounted (audit #327): the work is never lost.
import { act } from "react";
import * as Blockly from "scratch-blocks";
import { afterEach, describe, expect, it, vi } from "vitest";

import type { HostFunctions } from "@/bridge";
import { translate, type MessageKey } from "@/i18n";
import type { Project } from "@/project/convert";
import { defaultHost, installHost, mountApp, startupProject, waitUntil, type MountedApp } from "@/test/app";
import { button } from "@/test/render";

// jsdom never loads the picture of the blocks: the thumbnail of the saved file is left out.
vi.mock("@/thumbnail", async (original) => ({ ...(await original<typeof import("@/thumbnail")>()), blocksThumbnail: async () => null }));

const t = (key: MessageKey) => translate("fr", key);
const project: Project = {
	format: "scratch2arduino-project",
	formatVersion: 2,
	name: "Mien",
	board: "uno",
	variables: [],
	scripts: [{ x: 40, y: 40, blocks: [{ id: "start", type: "events_when_program_starts" }] }],
};
const installer = "https://example.invalid/Scratch2Arduino-9.9.9-setup.exe";

let mounted: MountedApp | null = null;
afterEach(async () => {
	await mounted?.unmount();
	mounted = null;
	vi.restoreAllMocks();
	vi.unstubAllGlobals();
});

/** A Windows host with an update to 9.9.9 and a project at a known path; `save` answers Save. */
async function mountWithChanges(save: HostFunctions["s2a_save"]) {
	const titles: string[] = [];
	const install = vi.fn(async () => true);
	const quit = vi.fn(async () => true);
	vi.spyOn(navigator, "userAgent", "get").mockReturnValue("Mozilla/5.0 (Windows NT 10.0; Win64; x64)");
	vi.stubGlobal(
		"fetch",
		vi.fn(async () =>
			Response.json([
				{ tag_name: "v9.9.9", html_url: "https://example.invalid/9.9.9", assets: [{ name: "setup.exe", browser_download_url: installer }] },
			])
		)
	);
	installHost({
		...defaultHost(),
		s2a_hello: async () => ({ language: "fr", version: "1.0.0", system: "windows" }),
		s2a_settings: async () => ({ language: "fr", checkUpdates: true, theme: "light" }),
		s2a_set_title: async (title: string) => {
			titles.push(title);
		},
		s2a_startup_project: startupProject(project),
		s2a_save: save,
		s2a_install_update: install,
		s2a_quit: quit,
	});
	mounted = await mountApp();
	await waitUntil(() => button(t("settings.install_update")) !== undefined, "the update notice");
	const workspace = mounted.workspace()!;
	await act(async () => {
		const block = workspace.newBlock("pins_builtin_led") as Blockly.BlockSvg;
		block.initSvg();
		block.render();
	});
	await waitUntil(() => titles.some((title) => title.startsWith("* ")), "the project marked as changed");
	return { install, quit, titles, workspace };
}

const dialogButton = (key: MessageKey) =>
	[...document.querySelectorAll<HTMLButtonElement>("[role=dialog] button")].find((element) => element.textContent === t(key));

describe("update with unsaved work", () => {
	it("asks once for two clicks, and Cancel keeps the program open", async () => {
		const save = vi.fn(async () => "/projets/test.s2a");
		const { install, titles, workspace } = await mountWithChanges(save);

		await act(async () => button(t("settings.install_update"))!.click());
		await act(async () => button(t("settings.install_update"))?.click());
		await waitUntil(() => dialogButton("unsaved.cancel") !== undefined, "the unsaved changes question");
		expect(document.querySelectorAll("[role=dialog]")).toHaveLength(1);

		await act(async () => dialogButton("unsaved.cancel")!.click());
		await waitUntil(() => dialogButton("unsaved.cancel") === undefined, "the question closed");
		expect(install).not.toHaveBeenCalled();
		expect(save).not.toHaveBeenCalled();
		// The work is still there, still marked as not saved.
		expect(workspace.getAllBlocks(false).some((block) => block.type === "pins_builtin_led")).toBe(true);
		expect(titles.at(-1)?.startsWith("* ")).toBe(true);
	}, 60_000);

	it("saves first, then starts the installer", async () => {
		const order: string[] = [];
		const save = vi.fn(async () => {
			order.push("save");
			return "/projets/test.s2a";
		});
		const { install, quit } = await mountWithChanges(save);
		install.mockImplementation(async () => {
			order.push("install");
			return true;
		});

		await act(async () => button(t("settings.install_update"))!.click());
		await waitUntil(() => dialogButton("unsaved.save") !== undefined, "the unsaved changes question");
		await act(async () => dialogButton("unsaved.save")!.click());
		await waitUntil(() => install.mock.calls.length > 0, "the installer started");
		expect(order).toEqual(["save", "install"]);
		await waitUntil(() => quit.mock.calls.length > 0, "the program closed once saved (audit #308)");
		expect(install).toHaveBeenCalledWith(installer, "fr");
	}, 60_000);
});
