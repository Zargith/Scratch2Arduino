import { act, createRef, type RefObject, useImperativeHandle } from "react";
import { afterEach, describe, expect, it, vi } from "vitest";

import type { EditorHandle } from "@/Editor";
import { type LiveSession, useLiveSession } from "@/hooks/useLiveSession";
import { clearHost, installHost, waitUntil } from "@/test/app";
import { renderUi, type Rendered } from "@/test/render";

let rendered: Rendered | null = null;
afterEach(() => {
	rendered?.unmount();
	rendered = null;
	clearHost();
});

interface StatusSpies {
	inform: (message: string) => void;
	refresh: (message: string) => void;
}

function Session({
	editor,
	handle,
	status = { inform: vi.fn(), refresh: vi.fn() },
	onNeedsPassword = vi.fn(),
	fail = vi.fn(),
}: {
	editor: RefObject<EditorHandle | null>;
	handle: RefObject<LiveSession | null>;
	status?: StatusSpies;
	onNeedsPassword?: (message: string) => void;
	fail?: (error: unknown) => void;
}) {
	const session = useLiveSession({
		editor,
		currentProject: () => ({ format: "scratch2arduino-project", formatVersion: 2, name: "", board: "uno", variables: [], scripts: [] }),
		t: (key) => key,
		fail,
		inform: status.inform,
		refresh: status.refresh,
		showOutput: vi.fn(),
		onFailed: vi.fn(),
		onNeedsFirmware: vi.fn(),
		onNeedsPassword,
	});
	useImperativeHandle(handle, () => session, [session]);
	return null;
}

function quietEditor(): RefObject<EditorHandle | null> {
	const editor = createRef<EditorHandle>() as RefObject<EditorHandle | null>;
	editor.current = {
		save: vi.fn(() => ({})),
		variables: () => [],
		thumbnail: async () => null,
		highlight: vi.fn(),
		focusBlock: vi.fn(),
		showRunning: vi.fn(),
		insert: vi.fn(),
	};
	return editor;
}

const running = "Mode Live : tes blocs s'exécutent sur la carte. Modifie-les, la carte suit !";
const finished = "Tous les blocs ont été exécutés.";

describe("useLiveSession", () => {
	it("asks before the project's Wi-Fi password is saved on the board", async () => {
		installHost({
			s2a_live_state: async () => ({ state: "needs_password", message: "Ce projet enregistre un mot de passe." }),
		});
		const onNeedsPassword = vi.fn();
		const handle = createRef<LiveSession>() as RefObject<LiveSession | null>;
		rendered = renderUi(<Session editor={quietEditor()} handle={handle} onNeedsPassword={onNeedsPassword} />);
		await act(async () => handle.current!.start(async () => true));
		await waitUntil(() => onNeedsPassword.mock.calls.length > 0, "the password question");

		expect(onNeedsPassword).toHaveBeenCalledWith("Ce projet enregistre un mot de passe.");
	});

	// #366: the "running" status came back after every edit, even once the child had closed it.
	it("does not open the Live status again after an edit", async () => {
		let polls = 0;
		installHost({
			s2a_live_state: async () => {
				polls += 1;
				return { state: "running", message: running };
			},
			s2a_live_update: async () => ({ ok: true }),
		});
		const status = { inform: vi.fn(), refresh: vi.fn() };
		const handle = createRef<LiveSession>() as RefObject<LiveSession | null>;
		rendered = renderUi(<Session editor={quietEditor()} handle={handle} status={status} />);
		await act(async () => handle.current!.start(async () => true));
		await waitUntil(() => status.inform.mock.calls.length > 0, "the Live status");

		const sent = vi.fn();
		act(() => handle.current!.scheduleUpdate(sent)); // the child edits the blocks
		await waitUntil(() => sent.mock.calls.length > 0, "the update sent");
		const after = polls;
		await waitUntil(() => polls >= after + 3, "polls after the edit");

		expect(status.inform).toHaveBeenCalledTimes(1);
		expect(status.refresh).not.toHaveBeenCalled();
	});

	// #366: blocks that finished start again at an edit: the status follows, but only if still on screen.
	it("only refreshes a status already shown when the finished blocks start again", async () => {
		const answers = [running, running, finished, finished, running];
		let polls = 0;
		installHost({
			s2a_live_state: async () => {
				const message = answers[Math.min(polls, answers.length - 1)];
				polls += 1;
				return { state: message === finished ? "finished" : "running", message };
			},
		});
		const status = { inform: vi.fn(), refresh: vi.fn() };
		const handle = createRef<LiveSession>() as RefObject<LiveSession | null>;
		rendered = renderUi(<Session editor={quietEditor()} handle={handle} status={status} />);
		await act(async () => handle.current!.start(async () => true));
		await waitUntil(() => polls >= answers.length + 2, "the blocks finished and started again");

		expect(status.inform.mock.calls).toEqual([[running], [finished]]);
		expect(status.refresh.mock.calls).toEqual([[running]]);
	});

	// A "not applied" hint replaced the status: once the blocks run again, the status replaces the hint.
	it("replaces a not-applied hint with the Live status once the edit is accepted", async () => {
		let accepted = false;
		let polls = 0;
		installHost({
			s2a_live_state: async () => {
				polls += 1;
				return { state: "running", message: running };
			},
			s2a_live_update: async () => (accepted ? { ok: true } : { ok: false, message: "bloc incomplet" }),
		});
		const status = { inform: vi.fn(), refresh: vi.fn() };
		const handle = createRef<LiveSession>() as RefObject<LiveSession | null>;
		rendered = renderUi(<Session editor={quietEditor()} handle={handle} status={status} />);
		await act(async () => handle.current!.start(async () => true));
		await waitUntil(() => status.inform.mock.calls.length > 0, "the Live status");

		act(() => handle.current!.scheduleUpdate(vi.fn()));
		await waitUntil(() => status.inform.mock.calls.length > 1, "the not-applied hint");
		expect(status.inform).toHaveBeenLastCalledWith("live.not_applied");

		accepted = true;
		act(() => handle.current!.scheduleUpdate(vi.fn()));
		await waitUntil(() => status.refresh.mock.calls.length > 0, "the status back");
		const after = polls;
		await waitUntil(() => polls >= after + 3, "more polls");
		expect(status.refresh.mock.calls).toEqual([[running]]);
		expect(status.inform).toHaveBeenCalledTimes(2);
	});

	// #319: each poll serialized the whole workspace only to read the names of the variables.
	it("reads the variable names without saving the whole workspace at each poll", async () => {
		let polls = 0;
		installHost({
			s2a_live_state: async () => {
				polls += 1;
				return { state: "running", variables: { v1: polls } };
			},
		});
		const save = vi.fn(() => ({}));
		let names = "score";
		const editor = createRef<EditorHandle>() as RefObject<EditorHandle | null>;
		editor.current = {
			save,
			variables: () => [{ id: "v1", name: names }],
			thumbnail: async () => null,
			highlight: vi.fn(),
			focusBlock: vi.fn(),
			showRunning: vi.fn(),
			insert: vi.fn(),
		};
		const handle = createRef<LiveSession>() as RefObject<LiveSession | null>;
		rendered = renderUi(<Session editor={editor} handle={handle} />);
		await act(async () => handle.current!.start(async () => true));
		await waitUntil(() => polls >= 3, "three polls");
		const first = handle.current!.variableNames;
		expect(first.get("v1")).toBe("score");
		await waitUntil(() => polls >= 5, "two more polls");
		expect(handle.current!.variableNames).toBe(first); // nothing changed: the same Map, no re-render

		names = "points"; // the child renamed the variable
		await waitUntil(() => handle.current!.variableNames.get("v1") === "points", "the new name");
		expect(handle.current!.variableNames).not.toBe(first);
		expect(save).not.toHaveBeenCalled();
	});

	// Audit #321: the button said "paused" (Next block enabled) while the board still ran.
	it("goes back to running when the board refuses to pause", async () => {
		installHost({
			s2a_live_state: async () => ({ state: "running", message: running }),
			s2a_live_pause: async () => {
				throw "La carte ne répond plus.";
			},
		});
		const fail = vi.fn();
		const handle = createRef<LiveSession>() as RefObject<LiveSession | null>;
		rendered = renderUi(<Session editor={quietEditor()} handle={handle} fail={fail} />);
		await act(async () => handle.current!.start(async () => true));
		await waitUntil(() => handle.current!.live, "Live started");

		await act(async () => handle.current!.togglePause());
		await waitUntil(() => fail.mock.calls.length > 0, "the failure told");

		expect(fail).toHaveBeenCalledWith("La carte ne répond plus.");
		expect(handle.current!.paused).toBe(false);
	});
});
