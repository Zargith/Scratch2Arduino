import { Button, Group, Modal, Stack, TextInput } from "@mantine/core";
import { forwardRef, useEffect, useImperativeHandle, useRef, useState } from "react";
import { KeyboardNavigation } from "@blockly/keyboard-navigation";
import * as Blockly from "scratch-blocks";

import {
	blocksTheme,
	CREATE_FUNCTION_CALLBACK,
	CREATE_VARIABLE_CALLBACK,
	defineBlocks,
	FUNCTION_TYPE,
	INSERT_GROUP_CALLBACK_PREFIX,
	MANAGE_LIBRARY_CALLBACK,
	OPEN_CODE_CALLBACK,
	setCurrentBoard,
	setEditFunctionHandler,
	clearEditFunctionHandler,
	setUserDeclarations,
	toolbox,
	type UserDeclaration,
} from "@/blocks/definitions";
import {
	changeFunctionParameters,
	functionParameters,
	registerParametersSerializer,
	setFunctionParameters,
	syncFunctionBlocks,
} from "@/blocks/functions";
import type { Board, Language } from "@/catalog";
import { FunctionDialog, type FunctionDraft } from "@/FunctionDialog";
import { KeyboardHelp } from "@/KeyboardHelp";
import { promptSlot } from "@/promptSlot";
import { translate, type MessageKey } from "@/i18n";
import { groupToBlocks, stackToGroup, type SavedGroup, type VariableInfo } from "@/myBlocks";
import { blocksThumbnail } from "@/thumbnail";
import type { BlockState, Project, WorkspaceState } from "@/project/convert";
import { applyLocks } from "@/locks";

const noDeclarations: UserDeclaration[] = [];

type WorkspaceLoadState = Parameters<typeof Blockly.serialization.workspaces.load>[0];

export interface EditorHandle {
	save(): WorkspaceState;
	/** Ids and names of the variables, read without saving the whole workspace (Live polls, #319). */
	variables(): { id: string; name: string }[];
	/** Picture of the blocks for the thumbnail of the saved file (PNG data URL), null when none. */
	thumbnail(): Promise<string | null>;
	/** Highlights blocks reported by Check/Upload and scrolls to the first; cleared by the next edit. */
	/** `center`: move the view to the first block (default). */
	highlight(blockIds: string[], center?: boolean): void;
	/** Selects a block and gives it the keyboard focus (the "Show the block" button, audit #324). */
	focusBlock(blockId: string): void;
	/** Live mode: the scripts holding these blocks glow, as in Scratch. */
	showRunning(blockIds: string[]): void;
	/** Adds a "My blocks" group to the workspace. */
	insert(group: Project): void;
}

interface EditorProps {
	language: Language;
	board: Board | undefined;
	/** State restored when the editor is created (language switch, project opened). */
	initialState: WorkspaceState;
	onChange(): void;
	/** Some scripts could not be shown (the others are). */
	onLoadError?(lostScripts: number): void;
	/** A change made from a callback (inserting a group, the function window) failed half way: told to the user. */
	onError?(error: unknown): void;
	/** "My blocks" groups, listed in their palette category. */
	library: SavedGroup[];
	/** The user saved a stack to "My blocks" under this name. */
	onSaveGroup(blocks: Project, name: string): void;
	onManageLibrary(): void;
	/** Functions and variables of "My code", listed in their palette category. */
	userDeclarations?: UserDeclaration[];
	/** Blocks the interactive tutorial validated: they cannot be moved, deleted or changed. */
	lockedBlocks?: string[];
	/** The button of an empty "My code" category: go to the code view. */
	onOpenCode?(): void;
}

interface PromptRequest {
	message: string;
	value: string;
	resolve(value: string | null): void;
}

const LOOSE = "S2A_LOOSE_BLOCK";
const noLocks: string[] = [];

const SAVE_TO_LIBRARY = "s2a_save_to_library";
const EDIT_FUNCTION = "s2a_edit_function";

/** The function window, opened from a block's menu. */
let openFunctionWindow: ((id: string) => void) | null = null;

/** Right-click on a "define" or "call" block: "Edit the function" (name and inputs). */
function registerEditFunction() {
	const registry = Blockly.ContextMenuRegistry.registry;
	if (registry.getItem(EDIT_FUNCTION)) return;
	registry.register({
		id: EDIT_FUNCTION,
		scopeType: Blockly.ContextMenuRegistry.ScopeType.BLOCK,
		displayText: () => translate(menuLanguage, "functions.edit"),
		preconditionFn: (scope) =>
			scope.block &&
			!scope.block.isInFlyout &&
			(scope.block.type === "functions_define" || scope.block.type === "functions_call") &&
			scope.block.getFieldValue("FUNCTION") &&
			openFunctionWindow
				? "enabled"
				: "hidden",
		callback: (scope) => {
			const id = scope.block?.getFieldValue("FUNCTION");
			if (id) openFunctionWindow?.(String(id));
		},
		weight: 9,
	});
}

/** What the "Save to My blocks" menu entry does in the editor currently shown. */
let saveToLibrary: ((block: Blockly.BlockSvg) => void) | null = null;
let menuLanguage: Language = "fr";

/** Right-click on a block: "Save to My blocks" (the block and the ones below it). */
function registerSaveToLibrary() {
	const registry = Blockly.ContextMenuRegistry.registry;
	if (registry.getItem(SAVE_TO_LIBRARY)) return;
	registry.register({
		id: SAVE_TO_LIBRARY,
		scopeType: Blockly.ContextMenuRegistry.ScopeType.BLOCK,
		displayText: () => translate(menuLanguage, "library.save"),
		preconditionFn: (scope) => (scope.block && !scope.block.isInFlyout && saveToLibrary ? "enabled" : "hidden"),
		callback: (scope) => {
			if (scope.block) saveToLibrary?.(scope.block);
		},
		weight: 10,
	});
}

function variablesOf(workspace: Blockly.Workspace): VariableInfo[] {
	return workspace
		.getVariableMap()
		.getAllVariables()
		.map((variable) => {
			const info: VariableInfo = { id: variable.getId(), name: variable.getName(), type: variable.getType() };
			const inputs = variable.getType() === FUNCTION_TYPE ? functionParameters(variable.getId()) : [];
			return inputs.length > 0 ? { ...info, parameters: inputs } : info;
		});
}

/** Adds a "My blocks" group at the top left of the visible area, as one undo step. */
function insertGroup(workspace: Blockly.WorkspaceSvg, group: Project) {
	const insertion = groupToBlocks(group, variablesOf(workspace), () => Blockly.utils.idGenerator.genUid());
	const view = workspace.getMetricsManager().getViewMetrics(true);
	const x = view.left + 40;
	let y = view.top + 40;
	Blockly.Events.setGroup(true);
	try {
		for (const variable of insertion.create) {
			workspace.getVariableMap().createVariable(variable.name, variable.type, variable.id);
			if (variable.parameters) setFunctionParameters(variable.id, variable.parameters);
		}
		for (const state of insertion.blocks) {
			const block = Blockly.serialization.blocks.append(
				{ ...state, x, y } as unknown as Parameters<typeof Blockly.serialization.blocks.append>[0],
				workspace
			) as Blockly.BlockSvg;
			y += block.getHeightWidth().height + 24;
		}
		// A function the project already had keeps its own inputs: its calls take them.
		syncFunctionBlocks(workspace);
	} finally {
		Blockly.Events.setGroup(false);
	}
}

/** Text typed in a field, the project name or the serial monitor keeps its own shortcuts. */
function isTextTarget(target: EventTarget | null): boolean {
	return (
		target instanceof HTMLElement &&
		(target.isContentEditable || target.tagName === "INPUT" || target.tagName === "TEXTAREA" || target.tagName === "SELECT")
	);
}

/** Ctrl+Y redoes too (Blockly only knows Ctrl+Shift+Z), as in most Windows programs. */
function addRedoKey() {
	const registry = Blockly.ShortcutRegistry.registry;
	const key = registry.createSerializedKey(Blockly.utils.KeyCodes.Y, [Blockly.utils.KeyCodes.CTRL]);
	if (!(registry.getShortcutNamesByKeyCode(key) ?? []).includes(Blockly.ShortcutItems.names.REDO)) {
		registry.addKeyMapping(key, Blockly.ShortcutItems.names.REDO, true);
	}
}

/**
 * Blocks not attached under a start block do not run: they are shown greyed, like comments,
 * and come back to life as soon as they are attached again.
 */
function markLooseBlocks(workspace: Blockly.WorkspaceSvg) {
	if (workspace.isDragging()) return;
	const recordUndo = Blockly.Events.getRecordUndo();
	Blockly.Events.setRecordUndo(false);
	try {
		for (const block of workspace.getAllBlocks(false)) {
			const root = block.getRootBlock();
			const loose = !!(root.outputConnection || root.previousConnection);
			if (block.hasDisabledReason(LOOSE) !== loose) block.setDisabledReason(loose, LOOSE);
		}
	} finally {
		Blockly.Events.setRecordUndo(recordUndo);
	}
}

let keyboardStyles = false;
/** The focus rings of the keyboard navigation: once per page, before the first editor. */
function registerKeyboardStyles(): void {
	if (keyboardStyles) return;
	keyboardStyles = true;
	KeyboardNavigation.registerKeyboardNavigationStyles();
	// The palette's own arrow keys would answer each key a second time: the plugin moves in it.
	(Blockly.Toolbox.prototype as unknown as { onKeyDown_: (event: KeyboardEvent) => void }).onKeyDown_ = () => undefined;
}

/**
 * Keyboard navigation in the blocks (audit #324): arrows, Enter, T for the palette, M to move...
 * Its "/" opens our own help (in the user's language) instead of the plugin's English list.
 */
function startKeyboardNavigation(
	workspace: Blockly.WorkspaceSvg,
	language: Language,
	showHelp: () => void
): { dispose: () => void } {
	// Its menu items read these messages, which the scratch-blocks ones do not have.
	const say = (key: MessageKey) => translate(language, key);
	Object.assign(Blockly.Msg, {
		MOVE_BLOCK: say("kbnav.move_block"),
		MOVE_COMMENT: say("kbnav.move_comment"),
		EDIT_BLOCK_CONTENTS: say("kbnav.edit"),
		CUT_SHORTCUT: say("kbnav.cut"),
		COPY_SHORTCUT: say("kbnav.copy"),
		PASTE_SHORTCUT: say("kbnav.paste"),
		DELETE_BLOCK: say("kbnav.delete"),
		HELP_PROMPT: say("kbnav.help_prompt"),
	});
	const registry = Blockly.ShortcutRegistry.registry;
	// scratch-blocks maps Ctrl+C (and others) twice to the same shortcut: unregistering removes one
	// of them only, and the plugin, which replaces copy, cut and paste, then finds them taken.
	registry.setKeyMap(Object.fromEntries(Object.entries(registry.getKeyMap()).map(([key, names]) => [key, [...new Set(names)]])));
	const navigation = new KeyboardNavigation(workspace);
	const helpShortcut = "list_shortcuts";
	const pluginHelp = registry.getRegistry()[helpShortcut];
	if (pluginHelp) {
		registry.unregister(helpShortcut);
		registry.register({
			...pluginHelp,
			callback: () => {
				showHelp();
				return true;
			},
		});
	}
	return { dispose: () => navigation.dispose() };
}

export const Editor = forwardRef<EditorHandle, EditorProps>(function Editor(
	{ language, board, initialState, onChange, onLoadError, onError, library, onSaveGroup, onManageLibrary, userDeclarations = noDeclarations, onOpenCode, lockedBlocks = noLocks },
	ref
) {
	const container = useRef<HTMLDivElement>(null);
	const workspace = useRef<Blockly.WorkspaceSvg | null>(null);
	const onChangeRef = useRef(onChange);
	onChangeRef.current = onChange;
	const onLoadErrorRef = useRef(onLoadError);
	onLoadErrorRef.current = onLoadError;
	const onErrorRef = useRef(onError);
	onErrorRef.current = onError;
	const onSaveGroupRef = useRef(onSaveGroup);
	onSaveGroupRef.current = onSaveGroup;
	const onManageLibraryRef = useRef(onManageLibrary);
	onManageLibraryRef.current = onManageLibrary;
	const libraryRef = useRef(library);
	const declarationsRef = useRef(userDeclarations);
	const onOpenCodeRef = useRef(onOpenCode);
	onOpenCodeRef.current = onOpenCode;
	const refreshToolbox = useRef<(() => void) | null>(null);
	const [prompt, setPrompt] = useState<PromptRequest | null>(null);
	/** The question shown, outside React state: a second one cancels it at once (audit #196). */
	const questions = useRef(promptSlot<PromptRequest>());
	const ask = (request: PromptRequest) => {
		questions.current.show(request);
		setPrompt(request);
	};
	const [keysShown, setKeysShown] = useState(false);
	/** Function window: the function changed (its id), or "" for a new one; null when closed. */
	const [functionWindow, setFunctionWindow] = useState<{ id: string; draft: FunctionDraft | null } | null>(null);
	const glowing = useRef<Set<string>>(new Set());

	useImperativeHandle(ref, () => ({
		save: () => (workspace.current ? (Blockly.serialization.workspaces.save(workspace.current) as WorkspaceState) : {}),
		variables: () =>
			(workspace.current?.getVariableMap().getAllVariables() ?? []).map((variable) => ({ id: variable.getId(), name: variable.getName() })),
		thumbnail: async () => (workspace.current ? blocksThumbnail(workspace.current) : null),
		insert: (group) => {
			if (!workspace.current) return;
			try {
				insertGroup(workspace.current, group);
			} catch (error) {
				// Variables may be created without their blocks: the palette must show them, and the user is told.
				refreshToolbox.current?.();
				onErrorRef.current?.(error);
			}
		},
		showRunning: (blockIds) => {
			const target = workspace.current;
			if (!target) return;
			const roots = new Set(
				blockIds.map((id) => target.getBlockById(id)?.getRootBlock().id).filter((id): id is string => !!id)
			);
			for (const id of glowing.current) {
				if (!roots.has(id) && target.getBlockById(id)) Blockly.glowStack(id, false);
			}
			for (const id of roots) Blockly.glowStack(id, true);
			glowing.current = roots;
		},
		highlight: (blockIds, center = true) => {
			const target = workspace.current;
			if (!target) return;
			target.highlightBlock(null);
			const shown = blockIds.filter((id) => target.getBlockById(id));
			for (const id of shown) target.highlightBlock(id, true);
			if (center && shown[0]) target.centerOnBlock(shown[0]);
		},
		focusBlock: (blockId) => {
			const target = workspace.current;
			const block = target?.getBlockById(blockId);
			if (!target || !block) return;
			target.centerOnBlock(blockId);
			// Selected and focused: the keyboard (Delete, copy...) and screen readers reach it.
			Blockly.getFocusManager().focusNode(block);
		},
	}));

	useEffect(() => {
		const element = container.current;
		if (!element) return;
		Blockly.ScratchMsgs.setLocale(language);
		setUserDeclarations(declarationsRef.current);
		defineBlocks(language);
		const labels = {
			createVariable: translate(language, "variables.create"),
			createFunction: translate(language, "functions.create"),
			inputsOf: (name: string) => translate(language, "functions.inputs_of", { name }),
		};
		registerParametersSerializer();
		const myCode = () => ({ declarations: declarationsRef.current, empty: translate(language, "mycode.empty") });
		const libraryToolbox = () => ({
			title: translate(language, "library.title"),
			manage: translate(language, "library.manage"),
			groups: libraryRef.current.map(({ id, name }) => ({ id, name })),
		});
		// The palette's variable and function blocks are added once the project is loaded: built
		// before, they point at variables the workspace does not have yet, and Blockly invents
		// names for them that can clash with the project's own ("Variable "i" is already in use").
		registerKeyboardStyles();
		const created = Blockly.inject(element, {
			toolbox: toolbox(language, [], labels, [], libraryToolbox(), myCode()),
			theme: blocksTheme(),
			media: "./media/",
			trashcan: true,
			sounds: false,
			zoom: { controls: true, wheel: true, startScale: 0.675 },
			grid: { spacing: 40, length: 2, colour: "#ddd" },
		});
		// The zoom buttons and the bin are SVG drawn by Blockly: an SVG <title> names them on hover.
		for (const [name, key] of [
			["ZoomIn", "zoom.in"],
			["ZoomOut", "zoom.out"],
			["ZoomReset", "zoom.reset"],
			["Trash", "editor.trash"],
		] as const) {
			const title = document.createElementNS("http://www.w3.org/2000/svg", "title");
			title.textContent = translate(language, key);
			element.querySelector(`.blockly${name}`)?.prepend(title);
		}
		created.registerButtonCallback(CREATE_VARIABLE_CALLBACK, () => {
			Blockly.ScratchVariables.createVariable(created);
		});
		created.registerButtonCallback(CREATE_FUNCTION_CALLBACK, () => setFunctionWindow({ id: "", draft: null }));
		const editFunction = (id: string) => {
			const variable = created.getVariableMap().getVariableById(id);
			if (variable) setFunctionWindow({ id, draft: { name: variable.getName(), inputs: functionParameters(id) } });
		};
		setEditFunctionHandler(editFunction);
		openFunctionWindow = editFunction;
		registerEditFunction();
		created.registerButtonCallback(MANAGE_LIBRARY_CALLBACK, () => onManageLibraryRef.current());
		created.registerButtonCallback(OPEN_CODE_CALLBACK, () => onOpenCodeRef.current?.());
		const registerGroupButtons = () => {
			for (const group of libraryRef.current) {
				created.registerButtonCallback(`${INSERT_GROUP_CALLBACK_PREFIX}${group.id}`, () => {
					const current = libraryRef.current.find((candidate) => candidate.id === group.id);
					if (current) insertGroup(created, current.blocks);
				});
			}
		};
		registerGroupButtons();
		menuLanguage = language;
		registerSaveToLibrary();
		const saveHere = (block: Blockly.BlockSvg) => {
			const state = Blockly.serialization.blocks.save(block, { addCoordinates: false, addNextBlocks: true });
			if (!state) return;
			const group = stackToGroup(state as unknown as BlockState, variablesOf(created));
			ask({
				message: translate(language, "library.prompt"),
				value: "",
				resolve: (name) => {
					if (name !== null && name.trim() !== "") onSaveGroupRef.current(group, name.trim());
				},
			});
		};
		saveToLibrary = saveHere;
		Blockly.ScratchVariables.setPromptHandler((message, defaultValue, callback, _title, type) => {
			ask({
				message:
					type !== FUNCTION_TYPE
						? message || translate(language, "variables.prompt")
						: defaultValue // renaming gives the current name
							? translate(language, "functions.rename_prompt", { name: defaultValue })
							: translate(language, "functions.prompt"),
				value: defaultValue,
				resolve: (value) => {
					if (value !== null) callback(value, []);
				},
			});
		});
		Blockly.Events.disable();
		try {
			Blockly.serialization.workspaces.load(initialState as WorkspaceLoadState, created);
		} catch (error) {
			// A project the editor cannot show must not take the whole window down: show what can
			// be shown, script by script, and tell how many scripts are missing.
			console.error("cannot load the project into the editor", error);
			created.clear();
			let lost = 0;
			try {
				Blockly.serialization.workspaces.load(
					{ ...initialState, blocks: { languageVersion: 0, blocks: [] } } as WorkspaceLoadState,
					created
				);
			} catch {
				created.clear();
			}
			for (const top of initialState.blocks?.blocks ?? []) {
				try {
					Blockly.serialization.blocks.append(top as Parameters<typeof Blockly.serialization.blocks.append>[0], created);
				} catch {
					lost += 1;
				}
			}
			onLoadErrorRef.current?.(Math.max(lost, 1));
		} finally {
			Blockly.Events.enable();
		}
		Blockly.Events.disable(); // opening a project does not modify it
		try {
			syncFunctionBlocks(created);
			markLooseBlocks(created);
		} finally {
			Blockly.Events.enable();
		}
		const rebuildToolbox = () => {
			const idsOf = (type: string) =>
				created
					.getVariableMap()
					.getVariablesOfType(type)
					.map((variable) => ({ id: variable.getId(), name: variable.getName() }));
			registerGroupButtons();
			created.updateToolbox(toolbox(language, idsOf(""), labels, idsOf(FUNCTION_TYPE), libraryToolbox(), myCode()));
			// ScratchContinuousToolbox only redraws its flyout on request.
			(created.getToolbox() as { forceRerender?: () => void } | null)?.forceRerender?.();
		};
		refreshToolbox.current = rebuildToolbox;
		try {
			rebuildToolbox();
		} catch (error) {
			// A palette that cannot be completed must not hide the project.
			console.error("cannot fill the palette", error);
		}
		const variableEvents: string[] = [Blockly.Events.VAR_CREATE, Blockly.Events.VAR_DELETE, Blockly.Events.VAR_RENAME];
		const blockEvents: string[] = [Blockly.Events.BLOCK_CREATE, Blockly.Events.BLOCK_MOVE, Blockly.Events.BLOCK_DELETE];
		created.addChangeListener((event: Blockly.Events.Abstract) => {
			if (variableEvents.includes(event.type)) rebuildToolbox();
			if (blockEvents.includes(event.type)) markLooseBlocks(created);
			if (!event.isUiEvent) {
				created.highlightBlock(null);
				onChangeRef.current();
			}
		});
		workspace.current = created;
		const keyboard = startKeyboardNavigation(created, language, () => setKeysShown(true));

		// Blockly listens to the keyboard on its own area only, for the block that has the
		// keyboard focus. In the application window that focus is often on the page instead (a
		// click on a block does not always give it), so Ctrl+C, Ctrl+V, Ctrl+X, Ctrl+Z, Ctrl+Y...
		// pressed elsewhere are handed to Blockly, for the selected block.
		addRedoKey();
		const forwardShortcut = (event: KeyboardEvent) => {
			if (!(event.ctrlKey || event.metaKey) || event.defaultPrevented) return;
			if (event.target instanceof Node && element.contains(event.target)) return; // Blockly's own
			if (isTextTarget(event.target)) return;
			if (Blockly.ShortcutRegistry.registry.onKeyDown(created, event)) event.preventDefault();
		};
		document.addEventListener("keydown", forwardShortcut);

		const resize = new ResizeObserver(() => Blockly.svgResize(created));
		resize.observe(element);
		const asked = questions.current;
		return () => {
			try {
				keyboard.dispose();
			} catch (error) {
				// The rest must still run: a workspace left behind would keep its handlers.
				console.error("cannot stop the keyboard navigation", error);
			}
			document.removeEventListener("keydown", forwardShortcut);
			resize.disconnect();
			// Only this editor's own handlers: a newer editor may have set its own already (audit #196).
			if (saveToLibrary === saveHere) saveToLibrary = null;
			if (openFunctionWindow === editFunction) openFunctionWindow = null;
			clearEditFunctionHandler(editFunction);
			setPrompt(null);
			asked.answer(null);
			refreshToolbox.current = null;
			created.dispose();
			workspace.current = null;
		};
		// The editor is rebuilt (with key=language) when the language changes; initialState
		// is only read once.
		// eslint-disable-next-line react-hooks/exhaustive-deps
	}, []);

	useEffect(() => {
		setCurrentBoard(board);
	}, [board]);

	// After the effect that creates the workspace: also run when the editor is rebuilt.
	useEffect(() => {
		if (!workspace.current) return;
		Blockly.Events.disable(); // locking is not an edit of the project
		try {
			applyLocks(workspace.current, lockedBlocks);
		} finally {
			Blockly.Events.enable();
		}
	}, [lockedBlocks]);

	useEffect(() => {
		if (declarationsRef.current === userDeclarations) return;
		declarationsRef.current = userDeclarations;
		setUserDeclarations(userDeclarations);
		refreshToolbox.current?.();
	}, [userDeclarations]);

	useEffect(() => {
		if (libraryRef.current === library) return;
		libraryRef.current = library;
		refreshToolbox.current?.();
	}, [library]);

	/** The function window was closed with OK: create the function, or change it. */
	const functionDone = (name: string, inputs: { name: string; from: number | null }[]) => {
		const target = workspace.current;
		const opened = functionWindow;
		setFunctionWindow(null);
		if (!target || !opened) return;
		Blockly.Events.setGroup(true);
		try {
			if (opened.id === "") {
				const created = target.getVariableMap().createVariable(name, FUNCTION_TYPE);
				setFunctionParameters(
					created.getId(),
					inputs.map((input) => input.name)
				);
			} else {
				if (target.getVariableMap().getVariableById(opened.id)?.getName() !== name) {
					target.getVariableMap().renameVariable(target.getVariableMap().getVariableById(opened.id)!, name);
				}
				changeFunctionParameters(target, opened.id, inputs);
			}
		} catch (error) {
			// Whatever was applied before the failure stays: the palette and the project follow it.
			onErrorRef.current?.(error);
		} finally {
			Blockly.Events.setGroup(false);
		}
		refreshToolbox.current?.();
		onChangeRef.current();
	};

	const close = (value: string | null) => {
		setPrompt(null);
		questions.current.answer(value);
	};

	return (
		<>
			<div ref={container} style={{ position: "absolute", inset: 0 }} />
			<Modal opened={prompt !== null} onClose={() => close(null)} withCloseButton={false} centered title={prompt?.message}>
				<form
					onSubmit={(event) => {
						event.preventDefault();
						close(prompt?.value ?? null);
					}}
				>
					<Stack>
						<TextInput
							data-autofocus
							value={prompt?.value ?? ""}
							onChange={(event) => {
								const value = event.currentTarget.value;
								setPrompt((current) => (current ? { ...current, value } : current));
							}}
						/>
						<Group justify="flex-end">
							<Button variant="default" onClick={() => close(null)}>
								{translate(language, "dialog.cancel")}
							</Button>
							<Button type="submit">{translate(language, "dialog.ok")}</Button>
						</Group>
					</Stack>
				</form>
			</Modal>
			<KeyboardHelp opened={keysShown} t={(key) => translate(language, key)} onClose={() => setKeysShown(false)} />
			<FunctionDialog
				opened={functionWindow !== null}
				language={language}
				initial={functionWindow?.draft ?? null}
				nameTaken={(name) =>
					(workspace.current?.getVariableMap().getVariablesOfType(FUNCTION_TYPE) ?? []).some(
						(variable) => variable.getName() === name && variable.getId() !== functionWindow?.id
					)
				}
				onCancel={() => setFunctionWindow(null)}
				onDone={functionDone}
			/>
		</>
	);
});
