// Flows of Live mode and Upload with the whole editor mounted (audit #327): Live without re-upload,
// errors only when a button is pressed.
import { act } from "react";
import * as Blockly from "scratch-blocks";
import { afterEach, describe, expect, it, vi } from "vitest";

import type { HostFunctions, LiveSnapshot, Outcome } from "@/bridge";
import type { Project } from "@/project/convert";
import { defaultHost, installHost, mountApp, startupProject, waitUntil, type MountedApp } from "@/test/app";
import { translate } from "@/i18n";
import { button } from "@/test/render";

const project = (name: string, ...blocks: Project["scripts"][number]["blocks"]): Project => ({
	format: "scratch2arduino-project",
	formatVersion: 2,
	name,
	board: "uno",
	variables: [],
	scripts: [{ x: 40, y: 40, blocks: [{ id: "start", type: "events_when_program_starts" }, ...blocks] }],
});
const blink = project("Clignote", { id: "led", type: "pins_builtin_led", fields: { STATE: "ON" } });

/** The Live button, whatever the language of the first render. */
const liveButton = (state: "start" | "stop") => {
	const key = state === "start" ? "toolbar.live" : "toolbar.stop_live";
	return button(translate("fr", key)) ?? button(translate("en", key));
};

/** Host answers of Live mode on the virtual board, with the board state given by `states`. */
function liveHost(states: () => LiveSnapshot, extra: Partial<HostFunctions> = {}) {
	const stop = vi.fn(async () => undefined);
	const start = vi.fn(async () => ({ ok: true }));
	return {
		stop,
		start,
		host: {
			...defaultHost(),
			s2a_startup_project: startupProject(blink),
			s2a_live_start: start,
			s2a_live_stop: stop,
			s2a_live_state: async () => states(),
			s2a_live_update: async () => ({ ok: true }),
			s2a_sim_state: async () => null,
			s2a_wiring: async () => ({ parts: [], warnings: [] }) as never,
			s2a_board_packages: async () => [],
			...extra,
		} as Partial<HostFunctions>,
	};
}

let mounted: MountedApp | null = null;
afterEach(async () => {
	await mounted?.unmount();
	mounted = null;
	vi.restoreAllMocks();
});

describe("Live and Upload flows", () => {
	it("leaves Live mode and shows the message when the program fails on the board", async () => {
		let answers = 0;
		const failed: LiveSnapshot = { state: "failed", message: "La carte ne répond plus." };
		const { host, start } = liveHost(() => (++answers < 3 ? { state: "running" } : failed));
		installHost(host);
		mounted = await mountApp();
		await waitUntil(() => mounted!.workspace()?.getBlockById("led") != null, "the project");

		await act(async () => liveButton("start")!.click());
		await waitUntil(() => mounted!.text().includes(failed.message!), "the message of the board");
		expect(start).toHaveBeenCalledTimes(1);
		await waitUntil(() => liveButton("start") !== undefined, "the Live button back to its start state");
		expect(mounted.errors).toEqual([]);
	}, 60_000);

	it("starts Live mode once on a double click (audit #180)", async () => {
		let release: (value: { ok: boolean }) => void = () => undefined;
		const { host } = liveHost(() => ({ state: "running" }), {
			s2a_live_start: vi.fn(() => new Promise<{ ok: boolean }>((done) => (release = done))),
		});
		installHost(host);
		mounted = await mountApp();
		await waitUntil(() => mounted!.workspace()?.getBlockById("led") != null, "the project");

		await act(async () => liveButton("start")!.click());
		await act(async () => liveButton("start")?.click());
		await act(async () => release({ ok: true }));
		await waitUntil(() => liveButton("stop") !== undefined, "Live mode running");
		expect(host.s2a_live_start).toHaveBeenCalledTimes(1);
	}, 60_000);

	it("stops Live mode once when Stop is pressed", async () => {
		const { host, stop } = liveHost(() => ({ state: "running" }));
		installHost(host);
		mounted = await mountApp();
		await waitUntil(() => mounted!.workspace()?.getBlockById("led") != null, "the project");

		await act(async () => liveButton("start")!.click());
		await waitUntil(() => liveButton("stop") !== undefined, "Live mode running");
		await act(async () => liveButton("stop")!.click());
		await waitUntil(() => liveButton("start") !== undefined, "Live mode stopped");
		expect(stop).toHaveBeenCalledTimes(1);
	}, 60_000);

	it("says why Live mode cannot start with a half-built program, only once Live is pressed (#179)", async () => {
		const refusal = "Le bloc \"répéter\" est vide.";
		const { host } = liveHost(() => ({ state: "running" }), { s2a_live_start: vi.fn(async () => ({ ok: false, message: refusal })) });
		installHost(host);
		mounted = await mountApp();
		await waitUntil(() => mounted!.workspace()?.getBlockById("led") != null, "the project");
		expect(mounted.text()).not.toContain(refusal);

		await act(async () => liveButton("start")!.click());
		await waitUntil(() => mounted!.text().includes(refusal), "the refusal");
		expect(liveButton("start")).toBeDefined();
	}, 60_000);

	it("shows an Upload error only after Upload, on its block", async () => {
		const outcome: Outcome = { ok: false, message: "Le bloc \"répéter\" est vide.", blockIds: ["rep"] };
		const uploads: unknown[] = [];
		installHost({
			...defaultHost(),
			s2a_ports: async () => [{ address: "/dev/ttyACM0", label: "Arduino Uno", boardId: "uno" }],
			s2a_board_packages: async () => [],
			s2a_startup_project: startupProject(project("Cassé", { id: "rep", type: "control_repeat" })),
			s2a_upload: async (...args: unknown[]) => {
				uploads.push(args);
				return outcome;
			},
		} as Partial<HostFunctions>);
		const highlighted = vi.spyOn(Blockly.WorkspaceSvg.prototype, "highlightBlock");
		mounted = await mountApp();
		await waitUntil(() => mounted!.workspace()?.getBlockById("rep") != null, "the project");
		expect(mounted.text()).not.toContain(outcome.message);

		await mounted.click(translate("fr", "toolbar.upload"));
		await waitUntil(() => mounted!.text().includes(outcome.message), "the Upload message");
		expect(uploads).toHaveLength(1);
		expect(highlighted).toHaveBeenCalledWith("rep", true);
	}, 60_000);
});
