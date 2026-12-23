// Flows of Live mode and Upload with the whole editor mounted (audit #327): Live without re-upload,
// errors only when a button is pressed.
import { act } from "react";
import * as Blockly from "scratch-blocks";
import { afterEach, describe, expect, it, vi } from "vitest";

import type { HostFunctions, LiveSnapshot, Outcome, SimState } from "@/bridge";
import type { Project } from "@/project/convert";
import { defaultHost, installHost, mountApp, startupProject, waitUntil, type FakeHost, type MountedApp } from "@/test/app";
import { translate } from "@/i18n";
import { button, input } from "@/test/render";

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
function liveHost(states: () => LiveSnapshot, extra: FakeHost = {}) {
	const stop = vi.fn(async () => undefined);
	const start = vi.fn(async () => ({ ok: true }));
	const host: FakeHost & Pick<HostFunctions, "emb_live_start" | "emb_live_state"> = {
			...defaultHost(),
			emb_startup_project: startupProject(blink),
			emb_live_start: start,
			emb_live_stop: stop,
			emb_live_state: async () => states(),
			emb_live_update: async () => ({ ok: true }),
			emb_sim_state: async () => null,
			emb_wiring: async () => ({ components: [], warnings: [] }),
			emb_board_packages: async () => [],
			...extra,
	};
	return { stop, start, host };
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
		expect(answers).toBeGreaterThanOrEqual(3); // Live mode ran and asked the board
		await waitUntil(() => liveButton("start") !== undefined, "the Live button back to its start state");
		expect(mounted.errors).toEqual([]);
	}, 60_000);

	it("starts Live mode once on a double click (audit #180)", async () => {
		let release: (value: { ok: boolean }) => void = () => undefined;
		const { host } = liveHost(() => ({ state: "running" }), {
			emb_live_start: vi.fn(() => new Promise<{ ok: boolean }>((done) => (release = done))),
		});
		installHost(host);
		mounted = await mountApp();
		await waitUntil(() => mounted!.workspace()?.getBlockById("led") != null, "the project");

		await act(async () => liveButton("start")!.click());
		// While Live mode starts, the button is busy: a second click cannot start it again.
		expect(liveButton("start")?.disabled).toBe(true);
		await act(async () => liveButton("start")?.click());
		await act(async () => release({ ok: true }));
		await waitUntil(() => liveButton("stop") !== undefined, "Live mode running");
		expect(host.emb_live_start).toHaveBeenCalledTimes(1);
	}, 60_000);

	it("keeps the USB port while Live runs, even when a detection no longer lists it (#323)", async () => {
		// A USB port replaced by the virtual board would drive the simulation while the real board runs.
		const uno = { address: "/dev/ttyACM0", label: "Arduino Uno", boardId: "uno" };
		let plugged = true;
		const ports: string[] = [];
		const { host } = liveHost(() => ({ state: "running" }), {
			emb_ports: async () => (plugged ? [uno] : []),
			emb_live_start: vi.fn(async (_project: Project, port: string) => {
				ports.push(port);
				return { ok: true };
			}),
		});
		installHost(host);
		mounted = await mountApp();
		await waitUntil(() => mounted!.workspace()?.getBlockById("led") != null, "the project");
		const portField = () => input(translate("fr", "port.label")) ?? input(translate("en", "port.label"));
		await waitUntil(() => portField()?.value === uno.label, "the board found at start-up");

		await act(async () => liveButton("start")!.click());
		await waitUntil(() => liveButton("stop") !== undefined, "Live mode running");
		expect(ports).toEqual([uno.address]);

		plugged = false;
		const refresh = () => button(translate("fr", "port.refresh")) ?? button(translate("en", "port.refresh"));
		await act(async () => refresh()!.click());
		await act(async () => new Promise((done) => setTimeout(done, 50)));
		expect(portField()?.value).toBe(uno.label);
		expect(liveButton("stop")).toBeDefined();
		expect(mounted.errors).toEqual([]);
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

	it("stops Live mode when another project is opened (#284)", async () => {
		const other = project("Autre", { id: "other-led", type: "pins_builtin_led", fields: { STATE: "OFF" } });
		const update = vi.fn(async () => ({ ok: true }));
		const { host, stop } = liveHost(() => ({ state: "running" }), {
			emb_open: async () => ({ path: "/projets/autre.emboite", name: "/projets/autre.emboite", project: other }),
			emb_live_update: update,
		});
		installHost(host);
		mounted = await mountApp();
		await waitUntil(() => mounted!.workspace()?.getBlockById("led") != null, "the project");
		await act(async () => liveButton("start")!.click());
		await waitUntil(() => liveButton("stop") !== undefined, "Live mode running");

		const open = button(translate("fr", "toolbar.open")) ?? button(translate("en", "toolbar.open"));
		vi.spyOn(window, "confirm").mockReturnValue(true);
		await act(async () => open!.click());
		await waitUntil(() => mounted!.workspace()?.getBlockById("other-led") != null, "the other project");
		await waitUntil(() => liveButton("start") !== undefined, "Live mode stopped");
		expect(stop).toHaveBeenCalledTimes(1);
		await new Promise((resolve) => setTimeout(resolve, 600)); // longer than the delay of an update
		expect(update).not.toHaveBeenCalled(); // the new blocks never reach the old session
	}, 60_000);

	it("does not turn Live on when another project is opened while the board starts (#284)", async () => {
		const other = project("Autre", { id: "other-led", type: "pins_builtin_led", fields: { STATE: "OFF" } });
		let release: (value: Outcome) => void = () => undefined;
		const started = new Promise<Outcome>((resolve) => (release = resolve));
		const { host, stop } = liveHost(() => ({ state: "running" }), {
			emb_open: async () => ({ path: "/projets/autre.emboite", name: "/projets/autre.emboite", project: other }),
			emb_live_start: () => started,
		});
		installHost(host);
		mounted = await mountApp();
		await waitUntil(() => mounted!.workspace()?.getBlockById("led") != null, "the project");
		await act(async () => liveButton("start")!.click());

		const open = button(translate("fr", "toolbar.open")) ?? button(translate("en", "toolbar.open"));
		vi.spyOn(window, "confirm").mockReturnValue(true);
		await act(async () => open!.click());
		await waitUntil(() => mounted!.workspace()?.getBlockById("other-led") != null, "the other project");
		await act(async () => release({ ok: true, message: "" }));

		await waitUntil(() => stop.mock.calls.length >= 2, "the late session ended");
		expect(liveButton("stop")).toBeUndefined();
		expect(liveButton("start")).toBeDefined();
	}, 60_000);

	it("shows the blocks of an edit the board refuses, and clears them once an edit goes through (#285)", async () => {
		let answer: { ok: boolean; message?: string; blockIds?: string[] } = { ok: false, message: "A slot is empty.", blockIds: ["led"] };
		const update = vi.fn(async () => answer);
		const { host } = liveHost(() => ({ state: "running" }), { emb_live_update: update });
		installHost(host);
		mounted = await mountApp();
		await waitUntil(() => mounted!.workspace()?.getBlockById("led") != null, "the project");
		await act(async () => liveButton("start")!.click());
		await waitUntil(() => liveButton("stop") !== undefined, "Live mode running");

		const highlighted = vi.spyOn(Blockly.WorkspaceSvg.prototype, "highlightBlock");
		await act(async () => mounted!.workspace()!.getBlockById("led")!.setFieldValue("OFF", "STATE"));
		await waitUntil(() => highlighted.mock.calls.some(([id, on]) => id === "led" && on === true), "the refused block shown");

		answer = { ok: true };
		highlighted.mockClear();
		await act(async () => mounted!.workspace()!.getBlockById("led")!.setFieldValue("ON", "STATE"));
		await waitUntil(() => highlighted.mock.calls.some(([id]) => id === null), "the highlight cleared");

		// Live ends while a refused edit is shown: its highlight does not stay on the blocks.
		answer = { ok: false, message: "A slot is empty.", blockIds: ["led"] };
		highlighted.mockClear();
		await act(async () => mounted!.workspace()!.getBlockById("led")!.setFieldValue("OFF", "STATE"));
		await waitUntil(() => highlighted.mock.calls.some(([id, on]) => id === "led" && on === true), "the refused block shown again");
		highlighted.mockClear();
		await act(async () => liveButton("stop")!.click());
		await waitUntil(() => highlighted.mock.calls.some(([id]) => id === null), "the highlight cleared when Live stops");
	}, 60_000);

	// #319: the virtual board was asked every 100 ms whatever the answers, and answered after Stop.
	it("asks the virtual board again only once it answered, and not after Stop", async () => {
		let inFlight = 0;
		let most = 0;
		let asked = 0;
		const { host } = liveHost(() => ({ state: "running" }), {
			emb_sim_state: async () => {
				asked += 1;
				inFlight += 1;
				most = Math.max(most, inFlight);
				await new Promise((done) => setTimeout(done, 400));
				inFlight -= 1;
				return null;
			},
		});
		installHost(host);
		mounted = await mountApp();
		await waitUntil(() => mounted!.workspace()?.getBlockById("led") != null, "the project");

		await act(async () => liveButton("start")!.click());
		await waitUntil(() => asked >= 3, "three questions to the virtual board");
		expect(most).toBe(1);
		await act(async () => liveButton("stop")!.click());
		await waitUntil(() => inFlight === 0, "the last answer");
		const askedAtStop = asked;
		await act(async () => new Promise((done) => setTimeout(done, 300)));
		expect(asked).toBe(askedAtStop);
	}, 60_000);

	// #319: an answer of the virtual board that arrived after Stop was still drawn, over the next session.
	it("drops an answer of the virtual board that arrives after Stop", async () => {
		let release: (state: SimState) => void = () => undefined;
		let session = 1;
		const { host } = liveHost(() => ({ state: "running" }), {
			emb_sim_state: () =>
				session === 1
					? new Promise<SimState>((done) => (release = done)) // held until the next session runs
					: new Promise<SimState>(() => undefined), // the next session waits: nothing draws over
		});
		installHost(host);
		mounted = await mountApp();
		await waitUntil(() => mounted!.workspace()?.getBlockById("led") != null, "the project");
		const empty = () => [translate("fr", "sim.empty"), translate("en", "sim.empty")].some((text) => mounted!.text().includes(text));

		await act(async () => liveButton("start")!.click());
		await waitUntil(() => liveButton("stop") !== undefined && empty(), "the empty virtual board");
		await act(async () => new Promise((done) => setTimeout(done, 300))); // the first question is asked
		await act(async () => liveButton("stop")!.click());
		await waitUntil(() => liveButton("start") !== undefined, "Live mode stopped");
		session = 2;
		await act(async () => liveButton("start")!.click());
		await waitUntil(() => liveButton("stop") !== undefined && empty(), "the second session");

		const lit: SimState = {
			modes: { "13": "output" },
			outputs: { "13": { level: 255, pwm: false } },
			servos: {},
			tones: {},
			lcd: [],
			lcd16: [],
			oled: [],
			pixels: {},
			matrices: {},
			phone: [],
			pressed: {},
			analog: {},
			distances: {},
			climates: {},
		};
		await act(async () => release(lit));
		await act(async () => new Promise((done) => setTimeout(done, 300)));
		expect(empty()).toBe(true); // the board of the first session is not drawn
	}, 60_000);

	it("says why Live mode cannot start with a half-built program, only once Live is pressed (#179)", async () => {
		const refusal = "Le bloc \"répéter\" est vide.";
		const { host } = liveHost(() => ({ state: "running" }), { emb_live_start: vi.fn(async () => ({ ok: false, message: refusal })) });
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
		const uploads: Parameters<HostFunctions["emb_upload"]>[] = [];
		const host: FakeHost = {
			...defaultHost(),
			emb_ports: async () => [{ address: "/dev/ttyACM0", label: "Arduino Uno", boardId: "uno" }],
			emb_board_packages: async () => [],
			emb_startup_project: startupProject(project("Cassé", { id: "rep", type: "control_repeat" })),
			emb_upload: async (...args) => {
				uploads.push(args);
				return outcome;
			},
		};
		installHost(host);
		const highlighted = vi.spyOn(Blockly.WorkspaceSvg.prototype, "highlightBlock");
		mounted = await mountApp();
		await waitUntil(() => mounted!.workspace()?.getBlockById("rep") != null, "the project");
		expect(mounted.text()).not.toContain(outcome.message);

		await mounted.click(translate("fr", "toolbar.upload"));
		await waitUntil(() => mounted!.text().includes(outcome.message), "the Upload message");
		expect(uploads).toHaveLength(1);
		expect(uploads[0]?.[1]).toBe("/dev/ttyACM0");
		expect(highlighted).toHaveBeenCalledWith("rep", true);
	}, 60_000);
});
