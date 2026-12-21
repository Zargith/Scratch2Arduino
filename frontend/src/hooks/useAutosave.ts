import { useCallback, useEffect, useRef } from "react";

import { AutosaveTracker } from "@/autosave";
import { bridge, hasHost } from "@/bridge";
import type { MessageKey } from "@/i18n";
import type { Project } from "@/project/convert";

/** How often a modified project is copied aside by the host. */
const autosaveInterval = 15_000;

interface AutosaveOptions {
	/** The project on screen, read at each tick. */
	currentProject: () => Project;
	/** Where the project is saved ("" when it never was). */
	path: string;
	t: (key: MessageKey) => string;
	/** Told once when several autosaves in a row failed. */
	warn: (message: string) => void;
}

export interface Autosave {
	/** Number of edits made so far (only grows). */
	edits: () => number;
	/** Counts one more edit. */
	noteEdit: () => void;
	/** The project on screen is saved or replaced: its autosaved copy is no longer needed. */
	forget: () => void;
	/**
	 * A save starts: no autosave of these edits while it (and its file dialog) runs, so that a copy
	 * cannot land after the host dropped it. Returns the edit count being saved.
	 */
	saveStarted: () => number;
	/** Resolves once the autosaves already started have ended (one must not land after a save). */
	settled: () => Promise<unknown>;
	/** The save of `savedEdits` succeeded: the host dropped its autosaved copy. */
	saveSucceeded: (savedEdits: number) => void;
	/** The save of `savedEdits` ended (saved, cancelled or failed). */
	saveEnded: (savedEdits: number) => void;
}

/**
 * Every few seconds, a modified project is copied aside by the host, so that a crash loses little
 * (audit #170). Host calls run one after the other: a save never races with an older autosave.
 */
export function useAutosave({ currentProject, path, t, warn }: AutosaveOptions): Autosave {
	const edits = useRef(0);
	const tracker = useRef(new AutosaveTracker());
	const autosaving = useRef<Promise<unknown>>(Promise.resolve());
	const latest = useRef({ currentProject, path, t, warn });
	latest.current = { currentProject, path, t, warn };

	const noteEdit = useCallback(() => {
		edits.current += 1;
	}, []);

	const forget = useCallback(() => {
		tracker.current.forget(edits.current);
		if (!hasHost()) return;
		// A copy that cannot be removed (file locked by an antivirus) would be offered again at the next
		// start: the user is told (audit #295). The chain goes on whatever happens.
		autosaving.current = autosaving.current
			.then(() => bridge.autosaveClear())
			.catch(() => latest.current.warn(latest.current.t("status.autosave_clear_failed")));
	}, []);

	const saveStarted = useCallback(() => {
		const savedEdits = edits.current;
		tracker.current.beginSave();
		tracker.current.started(savedEdits);
		return savedEdits;
	}, []);
	const settled = useCallback(() => autosaving.current, []);
	const saveSucceeded = useCallback((savedEdits: number) => tracker.current.forget(savedEdits), []);
	const saveEnded = useCallback((savedEdits: number) => {
		tracker.current.released(savedEdits);
		tracker.current.endSave();
	}, []);
	const getEdits = useCallback(() => edits.current, []);

	// The timer reads the latest values through a ref: it is set once.
	useEffect(() => {
		if (!hasHost()) return;
		const timer = setInterval(() => {
			const count = edits.current;
			const copies = tracker.current;
			if (!copies.needs(count)) return;
			copies.started(count);
			const { currentProject: snapshot, path: savedPath } = latest.current;
			const project = snapshot();
			// Counted as saved only once the host has it: a failed copy is tried again at the next tick.
			autosaving.current = autosaving.current
				.then(() => bridge.autosave(project, savedPath))
				.then(
					() => copies.succeeded(count),
					() => {
						if (copies.failed(count)) latest.current.warn(latest.current.t("status.autosave_failed"));
					}
				);
		}, autosaveInterval);
		return () => clearInterval(timer);
	}, []);

	return {
		edits: getEdits,
		noteEdit,
		forget,
		saveStarted,
		settled,
		saveSucceeded,
		saveEnded,
	};
}
