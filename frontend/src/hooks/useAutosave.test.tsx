import { act } from "react";
import { createRoot } from "react-dom/client";
import { afterEach, describe, expect, it, vi } from "vitest";

import { bridge } from "@/bridge";
import type { Project } from "@/project/convert";

import { useAutosave, type Autosave } from "./useAutosave";

const t = (key: string) => key;

function mount(warn: (message: string) => void): { autosave: () => Autosave; unmount: () => void } {
	let current: Autosave | null = null;
	const Probe = () => {
		current = useAutosave({ currentProject: () => ({}) as Project, path: "", t: t as never, warn });
		return null;
	};
	const container = document.createElement("div");
	const root = createRoot(container);
	act(() => root.render(<Probe />));
	return {
		autosave: () => current as Autosave,
		unmount: () => act(() => root.unmount()),
	};
}

describe("useAutosave", () => {
	afterEach(() => {
		vi.restoreAllMocks();
		delete (window as { emb_hello?: unknown }).emb_hello;
	});

	it("tells the user when the old backup copy cannot be removed (audit #295)", async () => {
		(window as { emb_hello?: unknown }).emb_hello = () => Promise.resolve("{}");
		vi.spyOn(bridge, "autosaveClear").mockRejectedValue(new Error("locked"));
		const warn = vi.fn();
		const view = mount(warn);

		await act(async () => {
			view.autosave().forget();
			await view.autosave().settled();
		});

		expect(warn).toHaveBeenCalledWith("status.autosave_clear_failed");
		view.unmount();
	});

	it("stays quiet when the backup copy is removed", async () => {
		(window as { emb_hello?: unknown }).emb_hello = () => Promise.resolve("{}");
		vi.spyOn(bridge, "autosaveClear").mockResolvedValue(undefined as never);
		const warn = vi.fn();
		const view = mount(warn);

		await act(async () => {
			view.autosave().forget();
			await view.autosave().settled();
		});

		expect(warn).not.toHaveBeenCalled();
		view.unmount();
	});
});
