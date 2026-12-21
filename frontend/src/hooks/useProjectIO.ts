import { useCallback, useEffect, useEffectEvent, useRef, useState } from "react";

import {
	bridge,
	hasHost,
	HostMissingError,
	isNewerProject,
	type AutosavedProject,
	type OpenAnswer,
	type OpenedProject,
	type RecentProject,
} from "@/bridge";
import type { Language } from "@/catalog";
import { describeError } from "@/describeError";
import type { MessageKey } from "@/i18n";
import { hasUserCode, unknownBlockTypes, type Project } from "@/project/convert";
import type { Status } from "@/StatusBanner";
import type { UnsavedChoice } from "@/UnsavedChanges";
import { useAutosave } from "@/hooks/useAutosave";

interface ProjectIOOptions {
	/** The project on screen. */
	currentProject: () => Project;
	/** Picture of the project shown by the file browser (null when there is none). */
	thumbnail: (project: Project) => Promise<string | null>;
	/** Puts a project in the editor (name, board, blocks, code). */
	display: (project: Project) => void;
	/** First start: no project given, nothing to recover and no recent project. */
	onFirstStart: () => void;
	language: Language;
	t: (key: MessageKey, params?: Record<string, string>) => string;
	fail: (error: unknown) => void;
	setStatus: (status: Status | null) => void;
}

export interface ProjectIO {
	/** Where the project is saved ("" when it never was). */
	path: string;
	/** The project changed since it was opened or saved. */
	dirty: boolean;
	/** Counts an edit of the project. */
	markDirty: () => void;
	/** True when the project on screen may be replaced (nothing to lose, or the user agreed). */
	mayReplace: (question?: "new" | "open") => boolean;
	/** A new project replaces the one on screen: no file, nothing to save, no autosaved copy. */
	reset: () => void;
	/** Shows a project the host opened, read without loss. */
	showOpened: (opened: OpenedProject) => void;
	open: () => Promise<void>;
	/** True when saved. */
	save: () => Promise<boolean>;
	recent: RecentProject[];
	loadRecent: () => Promise<void>;
	openRecent: (recentPath: string) => Promise<void>;
	/** An autosaved copy left by a program that did not close normally, offered once at start-up. */
	restore: AutosavedProject | null;
	acceptRestore: () => void;
	discardRestore: () => void;
	/** Asked before the update installer closes Scratch2Arduino: save, ignore or cancel. */
	unsavedAsked: boolean;
	/** True when Scratch2Arduino may close now (nothing to save, saved, or changes ignored). */
	readyToClose: () => Promise<boolean>;
	/** Forgets a "discard" answer: asked again at the next close (an update that ended without closing). */
	forgetDiscard: () => void;
	answerUnsaved: (choice: UnsavedChoice) => void;
}

/** The project's file: open, save, recent projects, the autosaved copy, and the questions before losing changes. */
export function useProjectIO(options: ProjectIOOptions): ProjectIO {
	const { currentProject, display, language, t, fail, setStatus } = options;
	const [path, setPath] = useState("");
	const [dirty, setDirty] = useState(false);
	const [recent, setRecent] = useState<RecentProject[]>([]);
	const [restore, setRestore] = useState<AutosavedProject | null>(null);
	const autosave = useAutosave({
		currentProject,
		path,
		t,
		warn: (message) => setStatus({ kind: "info", message }),
	});
	const { noteEdit } = autosave;

	// What readyToClose sees now, not at the render that made it: an update asks twice, before and
	// after the download, and the edits (or the save) in between count (audit #308).
	const dirtyNow = useRef(false);
	const editCount = useRef(0);
	const discardedAt = useRef(-1);
	const markDirty = useCallback(() => {
		noteEdit();
		editCount.current += 1;
		dirtyNow.current = true;
		setDirty(true);
	}, [noteEdit]);
	const clearDirty = () => {
		dirtyNow.current = false; // at once: the state only changes at the next render
		setDirty(false);
	};

	/** Asks before unsaved changes are replaced: "new" for a new project, "open" for another file. */
	const mayReplace = (question: "new" | "open" = "new") => !dirty || window.confirm(t(question === "new" ? "confirm.new" : "confirm.open"));

	const reset = () => {
		setPath("");
		clearDirty();
		autosave.forget();
	};

	// Set once a project is on screen: the autosave found at start must not be offered over it (audit #170).
	const projectShown = useRef(false);

	const showOpened = (opened: OpenedProject) => {
		display(opened.project); // may throw on a malformed file: the path and the dirty flag stay then
		projectShown.current = true;
		setRestore(null);
		setPath(opened.path);
		clearDirty();
		const unknown = unknownBlockTypes(opened.project);
		autosave.forget();
		// A project found online can bring code the child never saw, run on the board at Upload (audit #312).
		const codeNotice = hasUserCode(opened.project) ? t("status.opened_with_code", { path: opened.name ?? opened.path }) : "";
		setStatus(
			unknown.length > 0
				? // Unknown blocks must not hide the code notice: it goes in the details.
					{ kind: "error", message: t("status.unknown_blocks"), details: [...unknown, ...(codeNotice ? ["", codeNotice] : [])].join("\n") }
				: codeNotice
					? { kind: "info", message: codeNotice }
					: { kind: "success", message: t("status.opened", { path: opened.name ?? opened.path }) }
		);
	};

	/**
	 * Shows a project the host opened. When this version cannot read all of it (made with a newer
	 * version, or blocks it does not know), the user chooses first: part of it may be lost (audit
	 * #188). False when the user kept the current project.
	 */
	const showAnswer = async (answer: OpenAnswer): Promise<boolean> => {
		let opened: OpenedProject;
		if (isNewerProject(answer)) {
			if (!window.confirm(t("confirm.newer_project"))) return false;
			opened = await bridge.openAnyway(language);
		} else {
			if (unknownBlockTypes(answer.project).length > 0 && !window.confirm(t("confirm.newer_project"))) return false;
			opened = answer;
		}
		showOpened(opened);
		return true;
	};

	const open = async () => {
		if (!mayReplace("open")) return; // audit #283: Open replaced unsaved changes without asking
		try {
			const opened = await bridge.open(language);
			if (opened) await showAnswer(opened);
		} catch (error) {
			fail(error);
		}
	};

	// A project dropped on the program's icon (or a double-clicked .s2a file) opens at start-up.
	const startupProject = useEffectEvent(() => bridge.startupProject(language));
	const showStartupAnswer = useEffectEvent((answer: OpenAnswer) => showAnswer(answer));
	const startupFailed = useEffectEvent((error: unknown) => fail(error));
	// A project the system hands over while the editor runs (double click in Finder, audit #309).
	const openGivenProject = useEffectEvent(async () => {
		if (!hasHost()) return;
		try {
			// The host is asked first, so the file is taken out of it whatever the user answers; a refusal
			// to replace unsaved changes drops it, as a cancelled Open does.
			const opened = await startupProject();
			if (opened && mayReplace("open")) await showAnswer(opened);
		} catch (error) {
			fail(error);
		}
	});
	useEffect(() => {
		const listener = () => void openGivenProject();
		window.addEventListener("s2a-open-file", listener);
		return () => window.removeEventListener("s2a-open-file", listener);
	}, []);
	const firstStart = useEffectEvent(() => options.onFirstStart());
	useEffect(() => {
		if (!hasHost()) return;
		// The autosave is read first: opening the startup project forgets it.
		const found = bridge.autosaved().catch(() => null);
		void found
			.then(() => startupProject())
			.then(async (opened) => {
				if (!opened) return "none";
				// Declined (a project from a newer version): the autosave can still be offered.
				return (await showStartupAnswer(opened)) ? "opened" : "declined";
			})
			.catch((error: unknown) => {
				startupFailed(error);
				return "failed";
			})
			.then(async (startup) => {
				const projectGiven = startup !== "none";
				const saved = await found;
				// The project given at start-up replaced the autosave: offering the old copy over it
				// would let a save destroy the project just opened (audit #170).
				if (saved && startup !== "opened" && !projectShown.current) setRestore(saved);
				else if (!projectGiven && (await bridge.recent().catch(() => null))?.length === 0) firstStart();
			});
	}, []);

	const save = async () => {
		// No autosave of these edits while the save (and its file dialog) runs: it could land
		// after the host dropped the autosave, and be offered again at the next start.
		const savedEdits = autosave.saveStarted();
		try {
			const project = currentProject();
			await autosave.settled(); // an older autosave must not land after the save
			const thumbnail = await options.thumbnail(project);
			const saved = await bridge.save(project, path, language, thumbnail);
			if (!saved) return false;
			setPath(saved);
			autosave.saveSucceeded(savedEdits); // the host dropped the autosave
			if (autosave.edits() === savedEdits) clearDirty();
			setStatus({ kind: "success", message: t("status.saved", { path: saved }) });
			return true;
		} catch (error) {
			fail(error);
			return false;
		} finally {
			autosave.saveEnded(savedEdits); // saved (forgotten above), cancelled or failed
		}
	};

	// Ctrl+S (Cmd+S on a Mac) saves, wherever the focus is.
	const saveFromKeyboard = useEffectEvent(() => void save());
	useEffect(() => {
		const onKey = (event: KeyboardEvent) => {
			if ((event.ctrlKey || event.metaKey) && !event.altKey && event.key.toLowerCase() === "s") {
				event.preventDefault();
				saveFromKeyboard();
			}
		};
		document.addEventListener("keydown", onKey);
		return () => document.removeEventListener("keydown", onKey);
	}, []);

	const loadRecent = async () => {
		if (!hasHost()) return;
		try {
			setRecent(await bridge.recent());
		} catch (error) {
			// The last list stays; the reason is told, not an empty menu.
			if (!(error instanceof HostMissingError))
				setStatus({ kind: "error", message: t("status.recent_unread", { message: describeError(error, t) }) });
		}
	};

	const openRecent = async (recentPath: string) => {
		if (!mayReplace("open")) return;
		try {
			await showAnswer(await bridge.openRecent(recentPath, language));
		} catch (error) {
			fail(error);
		}
	};

	const acceptRestore = () => {
		if (!restore) return;
		const { project } = restore;
		try {
			display(project); // first: a damaged copy must not change the path of the project on screen
		} catch (error) {
			fail(error);
			return;
		}
		setRestore(null);
		setPath(restore.path);
		markDirty(); // still to be saved: the copy stays until then
		setStatus({ kind: "success", message: t("status.restored", { name: project.name }) });
	};

	const discardRestore = () => {
		setRestore(null);
		if (!dirty) autosave.forget();
	};

	const [unsavedAsked, setUnsavedAsked] = useState(false);
	const unsavedAnswer = useRef<((choice: UnsavedChoice) => void) | null>(null);
	/** The question being asked: a second call waits for the same answer instead of replacing it (audit #196). */
	const closing = useRef<Promise<boolean> | null>(null);
	// The latest save, not the one of the render that made readyToClose (an update calls it twice).
	const latestSave = useRef<() => Promise<boolean>>(async () => false);
	useEffect(() => {
		latestSave.current = save;
	});
	const forgetDiscard = () => {
		discardedAt.current = -1;
	};
	const readyToClose = (): Promise<boolean> => {
		if (!dirtyNow.current || discardedAt.current === editCount.current) return Promise.resolve(true);
		if (closing.current) return closing.current;
		const asked = (async () => {
			const choice = await new Promise<UnsavedChoice>((resolve) => {
				unsavedAnswer.current = resolve;
				setUnsavedAsked(true);
			});
			if (choice === "cancel") return false;
			if (choice === "discard") {
				discardedAt.current = editCount.current; // not asked again unless something changes
				return true;
			}
			return latestSave.current();
		})().finally(() => {
			closing.current = null;
		});
		closing.current = asked;
		return asked;
	};
	const answerUnsaved = (choice: UnsavedChoice) => {
		setUnsavedAsked(false);
		unsavedAnswer.current?.(choice);
		unsavedAnswer.current = null;
	};

	return {
		path,
		dirty,
		markDirty,
		mayReplace,
		reset,
		showOpened,
		open,
		save,
		recent,
		loadRecent,
		openRecent,
		restore,
		acceptRestore,
		discardRestore,
		unsavedAsked,
		readyToClose,
		forgetDiscard,
		answerUnsaved,
	};
}
