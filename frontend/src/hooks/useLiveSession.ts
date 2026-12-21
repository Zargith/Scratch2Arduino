import { type RefObject, useCallback, useEffect, useEffectEvent, useRef, useState } from "react";

import { bridge, type LiveSnapshot } from "@/bridge";
import type { EditorHandle } from "@/Editor";
import type { MessageKey } from "@/i18n";
import { notAppliedHint } from "@/liveUpdate";
import type { Project } from "@/project/convert";

/** Points kept per graph: 30 s at one snapshot every 200 ms. */
const historyLength = 150;
/** Time between two questions to the board (the next one starts once the previous one answered). */
const pollInterval = 200;
/** Edited blocks are sent once the child stops dragging for this long. */
const updateDelay = 300;

interface LiveSessionOptions {
	editor: RefObject<EditorHandle | null>;
	currentProject: () => Project;
	t: (key: MessageKey) => string;
	fail: (error: unknown) => void;
	/** Shows an information in the status banner. */
	inform: (message: string) => void;
	/** Puts a new text in the information banner if it is still on screen; a closed banner stays closed. */
	refresh: (message: string) => void;
	/** The program printed its first line in this session: the output panel opens. */
	showOutput: () => void;
	/** The program failed on the board (Live mode has stopped). */
	onFailed: (snapshot: LiveSnapshot) => void;
	/** The board needs the Live firmware (Live mode has stopped): `message` explains why. */
	onNeedsFirmware: (message: string) => void;
	/** The project sets the board's Wi-Fi password and the user has not agreed yet (Live mode has stopped). */
	onNeedsPassword: (message: string) => void;
}

export interface LiveSession {
	live: boolean;
	/** Last state told by the board (null before the first answer). */
	snapshot: LiveSnapshot | null;
	/** Step-by-step mode: the blocks wait for the next step. */
	paused: boolean;
	/** Live mode is starting (the firmware may be uploading): a second click waits (audit #180). */
	starting: boolean;
	/** Names of the variables of the blocks, by id. */
	variableNames: Map<string, string>;
	/** Last values of each variable ("var:<id>") and sensor ("pin:<label>"), for the graphs. */
	history: (key: string) => number[];
	/** Runs `begin` (true when the board started), then shows the new session. */
	start: (begin: () => Promise<boolean>) => Promise<void>;
	/** Stops Live mode on the board. */
	stop: () => Promise<void>;
	/** Sends the edited blocks to the board after a short delay; `sent` runs when they leave. */
	scheduleUpdate: (sent: () => void) => void;
	togglePause: () => void;
	step: () => void;
}

/** Live mode: the blocks run on the board, which tells what it does several times a second. */
export function useLiveSession(options: LiveSessionOptions): LiveSession {
	const { editor, fail } = options;
	const [live, setLive] = useState(false);
	const [snapshot, setSnapshot] = useState<LiveSnapshot | null>(null);
	const [paused, setPaused] = useState(false);
	const [starting, setStarting] = useState(false);
	const [variableNames, setVariableNames] = useState<Map<string, string>>(new Map());
	const history = useRef<Map<string, number[]>>(new Map());
	/** The output panel opened by itself once in this Live session (at the first printed line). */
	const outputShown = useRef(false);
	/** Last Live message told: the banner changes only when it changes. */
	const liveMessage = useRef("");
	/** Live messages already shown in this session: they come back only in a banner still open (#366). */
	const shownMessages = useRef(new Set<string>());
	/** Why the last edit is not on the board yet; the Live status waits until the blocks run. */
	const notApplied = useRef<string | null>(null);
	const pendingUpdate = useRef<ReturnType<typeof setTimeout> | null>(null);
	/** Changes at each Live start and stop: an answer for an older session is dropped. */
	const session = useRef(0);

	const cancelUpdate = useCallback(() => {
		if (pendingUpdate.current) clearTimeout(pendingUpdate.current);
		pendingUpdate.current = null;
	}, []);
	/** True while the blocks of a refused edit are highlighted: only then is the highlight ours to clear. */
	const refusedShown = useRef(false);
	const clearRefused = useCallback(() => {
		refusedShown.current = false;
		editor.current?.highlight([]);
	}, [editor]);
	// Live stopped (by the user, an error or the end) or the editor closed: no update is left to send.
	useEffect(() => {
		session.current += 1;
		if (live) return;
		notApplied.current = null;
		cancelUpdate();
		if (refusedShown.current) clearRefused();
	}, [live, cancelUpdate, clearRefused]);
	useEffect(() => cancelUpdate, [cancelUpdate]);

	/** A Live message seen for the first time opens the banner; one already seen only updates an open banner. */
	const tell = (message: string) => {
		if (shownMessages.current.has(message)) {
			options.refresh(message);
			return;
		}
		shownMessages.current.add(message);
		options.inform(message);
	};

	/** One answer of the board: graphs, running blocks, output, and the end of the session. */
	const received = useEffectEvent((next: LiveSnapshot) => {
		const record = (key: string, value: number) => {
			const values = history.current.get(key) ?? [];
			values.push(value);
			if (values.length > historyLength) values.shift();
			history.current.set(key, values);
		};
		for (const [id, value] of Object.entries(next.variables ?? {})) record(`var:${id}`, value);
		for (const [pin, value] of Object.entries(next.readings ?? {})) record(`pin:${pin}`, value);
		setSnapshot(next);
		// The program printed something (print, printError, an error): show it, once.
		if ((next.outputCount ?? 0) > 0 && !outputShown.current) {
			outputShown.current = true;
			options.showOutput();
		}
		// Read from the variable map, not a full save of the workspace, and kept when unchanged (#319).
		const names = editor.current?.variables() ?? [];
		setVariableNames((current) =>
			names.length === current.size && names.every((variable) => current.get(variable.id) === variable.name)
				? current
				: new Map(names.map((variable) => [variable.id, variable.name] as const))
		);
		editor.current?.showRunning(next.running ?? []);
		if (next.state === "failed") {
			setLive(false);
			options.onFailed(next);
		} else if (next.state === "needs_firmware") {
			setLive(false);
			options.onNeedsFirmware(next.message ?? "");
		} else if (next.state === "needs_password") {
			setLive(false);
			options.onNeedsPassword(next.message ?? "");
		} else if (next.state === "stopped") {
			setLive(false);
		} else {
			// The status follows the language at the next poll.
			const message = next.paused && next.state === "running" ? options.t("live.paused") : (next.message ?? "");
			if (!notApplied.current) {
				if (message && message !== liveMessage.current) tell(message);
				liveMessage.current = message;
			}
		}
	});
	const lost = useEffectEvent((error: unknown) => {
		void bridge.liveStop().catch(() => undefined); // the board loop stops with the panel
		setLive(false);
		fail(error);
	});

	// While Live mode runs: show what the board does.
	useEffect(() => {
		if (!live) return;
		liveMessage.current = "";
		shownMessages.current = new Set();
		// Each poll starts once the previous one answered (never two in flight), and the first
		// failure stops Live with one message instead of repeating it (audit #179, #180).
		let stopped = false;
		let timer: ReturnType<typeof setTimeout> | undefined;
		const poll = () => {
			void bridge
				.liveState()
				.then((next) => {
					if (!stopped) received(next); // else an answer that arrived after Stop
				})
				.catch((error: unknown) => {
					if (stopped) return;
					stopped = true;
					lost(error);
				})
				.finally(() => {
					if (!stopped) timer = setTimeout(poll, pollInterval);
				});
		};
		timer = setTimeout(poll, pollInterval);
		return () => {
			stopped = true;
			clearTimeout(timer);
		};
	}, [live]);

	/** Bumped by every Stop: a start that was still waiting for the board must not turn Live on afterwards. */
	const generation = useRef(0);
	const liveNow = useRef(live);
	liveNow.current = live;
	const start = async (begin: () => Promise<boolean>) => {
		if (starting || leaving) return;
		setStarting(true);
		const started = generation.current;
		try {
			if (!(await begin())) return;
			if (started !== generation.current) {
				// Stop (a project was opened) came while the board was starting: end that session too.
				await bridge.liveStop().catch(fail);
				return;
			}
			setSnapshot(null);
			setPaused(false);
			outputShown.current = false;
			history.current = new Map();
			setLive(true);
		} catch (error) {
			fail(error);
		} finally {
			setStarting(false);
		}
	};

	/** True from Stop to its answer: blocks edited meanwhile (a project opened) must not reach the old session. */
	const stopping = useRef(false);
	const [leaving, setLeaving] = useState(false);
	// Stays set until Live is off on screen, so an edit between the answer and the render is not sent either.
	useEffect(() => {
		if (!live) stopping.current = false;
	}, [live]);
	const stop = async () => {
		cancelUpdate(); // an update sent after Stop would reach no session
		generation.current += 1;
		stopping.current = true;
		setLeaving(true);
		try {
			await bridge.liveStop().catch(fail);
		} finally {
			setLive(false);
			setLeaving(false);
			if (!liveNow.current) stopping.current = false;
		}
		editor.current?.showRunning([]);
	};

	const scheduleUpdate = (sent: () => void) => {
		cancelUpdate();
		if (stopping.current) return;
		pendingUpdate.current = setTimeout(() => {
			pendingUpdate.current = null;
			const current = session.current;
			void bridge
				.liveUpdate(options.currentProject())
				.then((result) => {
					if (current !== session.current) return; // Live stopped meanwhile
					const hint = notAppliedHint(result, options.t);
					if (hint && hint !== notApplied.current) options.inform(hint);
					// The blocks the board refused are shown (without moving the view under the child's hands);
					// an edit that went through clears them, and only them.
					const refused = hint ? (result?.blockIds ?? []) : [];
					if (refused.length > 0) {
						editor.current?.highlight(refused, false);
						refusedShown.current = true;
					} else if (refusedShown.current) {
						clearRefused();
					}
					const hintReplaced = notApplied.current !== null && !hint;
					notApplied.current = hint;
					// The blocks run again after a hint: the next poll puts the Live status back in its place.
					// After an edit that went through, nothing changes on screen (#366).
					if (hintReplaced) liveMessage.current = "";
				})
				.catch((error: unknown) => {
					if (current === session.current) fail(error);
				});
			sent();
		}, updateDelay);
	};

	/** Step-by-step mode: pause or let the blocks run again. */
	const togglePause = useCallback(() => {
		const next = !paused;
		setPaused(next);
		void bridge.livePause(next).catch((error: unknown) => {
			// The board did not change mode: the button must not say it did (audit #321).
			setPaused((current) => (current === next ? !next : current));
			fail(error);
		});
	}, [paused, fail]);
	const step = useCallback(() => {
		if (paused) void bridge.liveStep().catch(fail);
	}, [paused, fail]);

	const values = useCallback((key: string) => history.current.get(key) ?? [], []);

	return {
		live,
		snapshot,
		paused,
		// Check, Upload and the selectors wait while the board starts or stops (they would race for its port).
		starting: starting || leaving,
		variableNames,
		history: values,
		start,
		stop,
		scheduleUpdate,
		togglePause,
		step,
	};
}
