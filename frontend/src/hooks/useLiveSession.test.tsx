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

function Session({ editor, handle }: { editor: RefObject<EditorHandle | null>; handle: RefObject<LiveSession | null> }) {
	const session = useLiveSession({
		editor,
		currentProject: () => ({ format: "scratch2arduino-project", formatVersion: 2, name: "", board: "uno", variables: [], scripts: [] }),
		t: (key) => key,
		fail: vi.fn(),
		inform: vi.fn(),
		showOutput: vi.fn(),
		onFailed: vi.fn(),
		onNeedsFirmware: vi.fn(),
	});
	useImperativeHandle(handle, () => session, [session]);
	return null;
}

describe("useLiveSession", () => {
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
});
