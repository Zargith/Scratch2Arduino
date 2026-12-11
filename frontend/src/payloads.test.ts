import { describe, expect, it } from "vitest";

import { HostAnswerError, checkAutosaved, checkLibraryProblem, checkLiveSnapshot, checkOpened } from "@/payloads";

const project = { format: "scratch2arduino-project", formatVersion: 1, name: "Blink", board: "uno", variables: [], scripts: [] };

describe("checkOpened", () => {
	it("passes a project opened by the host, and null (cancelled)", () => {
		const opened = { path: "/home/me/blink.s2a", name: "blink.s2a", project };

		expect(checkOpened("s2a_open", opened)).toEqual(opened);
		expect(checkOpened("s2a_open", null)).toBeNull();
	});

	it("keeps only the fields of an opened project: a stray newer key does not make it a newer one", () => {
		expect(checkOpened("s2a_open", { path: "/p.s2a", project, newer: false, extra: 1 })).toEqual({ path: "/p.s2a", project });
	});

	it("rejects an answer that is not an opened project", () => {
		for (const answer of [undefined, "blink", { path: 3, project }, { path: "", project: {} }, { path: "", name: 4, project }]) {
			expect(() => checkOpened("s2a_open", answer), JSON.stringify(answer)).toThrow(HostAnswerError);
		}
	});

	it("passes a project from a newer version, which waits for the user's choice (audit #188)", () => {
		expect(checkOpened("s2a_open", { newer: true, name: "/home/me/futur.s2a" })).toEqual({ newer: true, name: "/home/me/futur.s2a" });
		expect(() => checkOpened("s2a_open", { newer: true })).toThrow(HostAnswerError);
		expect(() => checkOpened("s2a_open", { newer: "yes", name: "x" })).toThrow(HostAnswerError);
	});

	it("names the host function in the error", () => {
		expect(() => checkOpened("s2a_open_recent", {})).toThrow(expect.objectContaining({ fn: "s2a_open_recent" }));
	});
});

describe("checkAutosaved", () => {
	it("passes an autosaved copy, and null (nothing kept)", () => {
		const saved = { project, path: "", savedAt: 1764500000 };

		expect(checkAutosaved(saved)).toBe(saved);
		expect(checkAutosaved(null)).toBeNull();
	});

	it("rejects a copy without its time or project", () => {
		expect(() => checkAutosaved({ project, path: "" })).toThrow(HostAnswerError);
		expect(() => checkAutosaved({ project: null, path: "", savedAt: 1 })).toThrow(HostAnswerError);
	});
});

describe("checkLibraryProblem", () => {
	it("accepts null or a message, and refuses anything else", () => {
		expect(checkLibraryProblem(null)).toBeNull();
		expect(checkLibraryProblem({ message: "Rien n'est perdu." })).toEqual({ message: "Rien n'est perdu." });
		expect(() => checkLibraryProblem({ message: 3 })).toThrow(HostAnswerError);
		expect(() => checkLibraryProblem("oops")).toThrow(HostAnswerError);
	});
});

describe("checkLiveSnapshot", () => {
	it("passes a full snapshot of the Live mode", () => {
		const snapshot = {
			state: "running",
			message: "",
			running: ["b1"],
			paused: false,
			wiring: [{ message: "A0 floats", blockIds: ["b2"] }],
			problems: [],
			variables: { v1: 3 },
			readings: { A0: 512 },
			output: [{ text: "hello", error: false }],
			outputCount: 1,
			line: 0,
			file: "",
		};

		expect(checkLiveSnapshot(snapshot)).toEqual(snapshot);
		expect(checkLiveSnapshot({ state: "stopped" })).toEqual({ state: "stopped" });
	});

	it("keeps Live running when a value overflowed (NaN and Infinity arrive as null): leaves it out", () => {
		// bridge.cpp writes the Live state with nlohmann::json, which turns NaN and Infinity into null.
		const snapshot = JSON.parse(
			'{"state":"running","message":"","details":"","running":["b1"],"paused":false,"wiring":[],"problems":[],' +
				'"variables":{"v1":null,"v2":4},"readings":{"A0":null},"output":[],"outputCount":0,"line":0,"file":""}'
		);

		const checked = checkLiveSnapshot(snapshot);

		expect(checked.variables).toEqual({ v2: 4 });
		expect(checked.readings).toEqual({});
		expect(snapshot.variables).toEqual({ v1: null, v2: 4 }); // the answer itself is left as it was
	});

	it("rejects an unknown state or badly typed fields", () => {
		const bad = [
			null,
			{ state: "dancing" },
			{ state: "running", running: "b1" },
			{ state: "running", variables: { v1: "3" } },
			{ state: "running", variables: { v1: [] } },
			{ state: "running", readings: [] },
			{ state: "running", output: [{ text: 1, error: false }] },
			{ state: "running", wiring: [{ message: "x" }] },
			{ state: "running", outputCount: "1" },
			{ state: "failed", message: 42 },
		];
		for (const snapshot of bad) expect(() => checkLiveSnapshot(snapshot), JSON.stringify(snapshot)).toThrow(HostAnswerError);
	});
});

describe("bridge", () => {
	it("rejects s2a_open_recent answering without a project", async () => {
		const { bridge } = await import("@/bridge");
		window.s2a_open_recent = async () => null as never;
		try {
			await expect(bridge.openRecent("/home/me/blink.s2a", "fr")).rejects.toThrow(HostAnswerError);
		} finally {
			delete window.s2a_open_recent;
		}
	});
});
