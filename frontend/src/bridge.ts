// Calls into the native C++ host (apps/webview/bridge/bridge.cpp). The host binds each
// function with webview::bind; every call returns a promise. When the page runs in a
// plain browser (pnpm dev) the host is missing and calls report it instead of throwing.
import type { Language } from "@/catalog";
import type { SavedGroup } from "@/myBlocks";
import type { UserDeclaration } from "@/blocks/definitions";
import type { CodeProblem } from "@/program";
import type { Project } from "@/project/convert";
import {
	HostAnswerError,
	checkAutosaved,
	checkLibrary,
	checkLibraryProblem,
	checkLiveSnapshot,
	checkOpened,
	checkPorts,
	checkSavedGroup,
	checkSimState,
	checkWiring,
} from "@/payloads";

export interface HostInfo {
	language: Language;
	version: string;
	/** "windows", "macos-arm64", "macos-x86_64" or "linux" (since 1.3.2): which release file to download. */
	system?: string;
}

/** Wi-Fi of an ESP32 after emb_wifi_setup (see core LiveLink::NetworkState). */
export interface WifiSetup {
	ok: boolean;
	message: string;
	/** The board does not run the Live firmware: the user must agree to send it first (issue #306). */
	needsFirmware?: boolean;
	accessPoint: string;
	accessPointAddress: string;
	/** On the home network, "" when not joined. */
	address: string;
}

/** Wiring of a project (emb_wiring), already in the user's language. */
export interface WiringPlan {
	components: {
		kind: string;
		name: string;
		/** role: what the board pin is for, "PIN", "TRIG_PIN", "RED_PIN"... or the power ("GND", "5V"). */
		connections: { componentPin: string; boardPin: string; via: string; role?: string }[];
		note: string;
		blockIds: string[];
	}[];
	warnings: { message: string; blockIds: string[] }[];
	/** The diagram drawn by the core (SVG), absent for an unknown board. */
	svg?: string;
}

/** What the virtual board of the simulation shows (core sim::VirtualBoard::State), by pin label. */
export interface SimState {
	modes: Record<string, "input" | "pullup" | "output">;
	/** level 0-255 (0 or 255 for a digital pin); pwm: set by "analogWrite". */
	outputs: Record<string, { level: number; pwm: boolean }>;
	servos: Record<string, number>;
	/** IN1 pin of a stepper motor -> angle turned since Live started (degrees). Left out by older hosts. */
	steppers?: Record<string, number>;
	/** CLK pin of a TM1637 display -> its 4 characters ("  42", "----"), "" when off. Left out by older hosts. */
	digits?: Record<string, string>;
	/** Frequency now sounding (Hz). */
	tones: Record<string, number>;
	lcd: string[];
	lcd16: string[];
	oled: string[];
	/** NeoPixel pin -> [red, green, blue] of each LED. */
	pixels: Record<string, number[][]>;
	/** MAX7219 DIN pin -> 8 rows, left column = high bit. */
	matrices: Record<string, number[]>;
	/** Lines the program sent to the phone. */
	phone: string[];
	pressed: Record<string, boolean>;
	analog: Record<string, number>;
	distances: Record<string, number>;
	/** DHT pin -> [°C, %]. */
	climates: Record<string, number[]>;
}

/** An input changed on the virtual board. */
export type SimInput =
	| ["press", string, boolean]
	| ["analog", string, number]
	| ["distance", string, number]
	| ["climate", string, number, number]
	| ["phone", string];

export interface Port {
	address: string;
	label: string;
	boardId?: string;
	/** The serial port of a board paired over Bluetooth (macOS): for the Live mode only. */
	bluetooth?: boolean;
}

/** How an HC-05 / HC-06 module is wired to an Arduino board (see core live::BluetoothModule). */
export interface BluetoothModule {
	/** Board pin that receives (label printed on the board): wired to TXD of the module. */
	rx: string;
	/** Board pin that sends (label printed on the board): wired to RXD of the module. */
	tx: string;
	baud: number;
}

/** Result of emb_bluetooth_module. */
export interface ModuleSetup {
	ok: boolean;
	message: string;
	/** The board does not run the Live firmware: the user must agree to send it first (issue #306). */
	needsFirmware?: boolean;
}

/** Result of emb_bluetooth_search. */
export interface BluetoothSearch {
	ok: boolean;
	/** False on macOS: the board is paired in the system settings, then it is a serial port. */
	byAddress?: boolean;
	devices?: { name: string; address: string }[];
	message?: string;
	details?: string;
}

/** Result of a build or an upload, already explained in the user's language by the core. */
export interface Outcome {
	ok: boolean;
	message: string;
	details?: string;
	/** Blocks to show: validation errors, or where the compiler errors point. */
	blockIds?: string[];
	/** Validation warnings: the program was built anyway. */
	warnings?: string[];
	warningBlockIds?: string[];
	/** Text programs: the faulty lines (C++ compiler errors, Python/JavaScript syntax). */
	problems?: CodeProblem[];
}

/** needs_firmware: the board does not run the Live firmware and the user has not agreed yet to send it. */
export type LiveState =
	| "connecting"
	| "flashing"
	| "running"
	| "finished"
	| "stopped"
	| "failed"
	| "needs_firmware"
	| "needs_password";

export interface LiveSnapshot {
	state: LiveState;
	message?: string;
	details?: string;
	running?: string[];
	/** Step-by-step mode: the running blocks are the ones that run at the next "Next block". */
	paused?: boolean;
	/** Wiring check made when the Live mode started: inputs that look badly wired. */
	wiring?: { message: string; blockIds: string[] }[];
	problems?: string[];
	variables?: Record<string, number>;
	/** Sensor values read by the blocks, by pin label ("A0", "2"). */
	readings?: Record<string, number>;
	/** Last lines written by the program ("write to the serial monitor", print, printError)... */
	output?: OutputLine[];
	/** ...out of this many since Live mode started. */
	outputCount?: number;
	/** Python/JavaScript: line of the error that stopped the program (0: none)... */
	line?: number;
	/** ...in the program ("") or in "My code" ("user"). */
	file?: string;
}

export interface MonitorState {
	open: boolean;
	lines?: string[];
	count?: number;
	/** Why the connection stopped (board unplugged...), for the user. */
	message?: string;
	details?: string;
}

export interface OpenedProject {
	/** Where Save writes; empty for a project.json, which is never overwritten. */
	path: string;
	/** The file that was opened. */
	name?: string;
	project: Project;
}

/**
 * A project made with a newer Emboîte, not opened yet: part of it may be lost here, so the
 * user is asked first, then bridge.openAnyway() opens it (audit #188).
 */
export interface NewerProject {
	newer: true;
	/** The file that was chosen. */
	name: string;
}

/** What the open calls answer: the project, or a newer one waiting for the user's choice. */
export type OpenAnswer = OpenedProject | NewerProject;

export const isNewerProject = (answer: OpenAnswer): answer is NewerProject => "newer" in answer;

export interface RecentProject {
	path: string;
	/** File name without its extension. */
	name: string;
	/** Picture of the project (PNG data URL), left out when the file has none. */
	thumbnail?: string;
}

export interface AutosavedProject {
	project: Project;
	/** Where Save writes (the .emboite file it came from), or empty. */
	path: string;
	/** Seconds since 1970-01-01 UTC. */
	savedAt: number;
}

/** A line of the Live output: printed, or on the error output (printError, console.error, the error that stopped it). */
export interface OutputLine {
	text: string;
	error: boolean;
}

/** Settings of the editor, kept by the host (settings.json in the user's folder). */
export interface Settings {
	/** "fr" or "en"; "": the language of the system. */
	language: Language | "";
	/** Look for a newer release in the background at start-up. */
	checkUpdates: boolean;
	/** "light" or "dark"; "": the one of the system. */
	theme: "light" | "dark" | "";
}

/** A program rewritten in another language (core convert::convert). */
export interface Converted {
	code: string;
	/** Lines of the original code kept as comments, to convert by hand. */
	toCheck: number[];
}

/** A library installed for arduino-cli (core toolchain::InstalledLibrary). */
export interface InstalledLibrary {
	name: string;
	version: string;
	author: string;
	sentence: string;
	website: string;
	/** Headers to include in the code ("Servo.h"). */
	includes: string[];
	/** Comes with a board package (Wire, SoftwareSerial...): it cannot be removed. */
	builtIn: boolean;
}

/** A library of the Arduino registry (core toolchain::LibraryInfo). */
export interface RegistryLibrary {
	name: string;
	author: string;
	sentence: string;
	category: string;
	website: string;
	latestVersion: string;
	/** Oldest first. */
	versions: string[];
	architectures: string[];
}

/** Result of emb_library_install and emb_library_uninstall. */
export interface LibraryChange {
	ok: boolean;
	message: string;
	details: string;
}

/** Result of emb_board_package_install: `cancelled` when the user stopped it (nothing went wrong). */
export interface BoardPackageChange extends LibraryChange {
	cancelled?: boolean;
}

/** An optional family of boards (core toolchain::BoardPackage and its PackageState). */
export interface BoardPackage {
	id: string;
	/** In the language asked for: "Cartes ESP32". */
	name: string;
	/** Ids of the boards it provides. */
	boards: string[];
	/** Comes with the application (Arduino AVR): never installed or removed by the user. */
	shipped: boolean;
	/** Version the application installs, empty for the shipped package. */
	version: string;
	/** Empty when not installed. */
	installedVersion: string;
	/** What installing (or updating) it downloads; 0 when there is nothing to download. */
	downloadBytes: number;
	/** Space used once installed (measured when installed, else estimated). */
	diskBytes: number;
}

export interface HostFunctions {
	emb_hello(): Promise<HostInfo>;
	emb_generate(project: Project): Promise<string>;
	emb_expert_sketch(project: Project): Promise<string>;
	emb_code_declarations(language: string, code: string): Promise<UserDeclaration[]>;
	emb_wiring(project: Project, language: Language): Promise<WiringPlan>;
	emb_save_image(name: string, png: string, language: Language): Promise<string | null>;
	emb_open(language: Language): Promise<OpenAnswer | null>;
	emb_startup_project?(language: Language): Promise<OpenAnswer | null>;
	emb_open_anyway(language: Language): Promise<OpenedProject>;
	emb_save(project: Project, path: string, language: Language, thumbnail: string | null): Promise<string | null>;
	emb_recent(): Promise<RecentProject[]>;
	emb_settings(): Promise<Settings>;
	emb_save_settings(settings: Settings): Promise<boolean>;
	emb_open_url(url: string): Promise<boolean>;
	emb_install_update(url: string, language: Language): Promise<boolean | "cancelled">;
	emb_quit(): Promise<boolean>;
	emb_rosetta_state?(language: Language): Promise<{ missing: boolean; message: string }>;
	emb_rosetta_install?(language: Language): Promise<{ ok: boolean; message: string }>;
	emb_convert(code: string, from: string, to: string): Promise<Converted>;
	emb_open_recent(path: string, language: Language): Promise<OpenAnswer>;
	emb_autosave(project: Project, path: string): Promise<null>;
	emb_autosaved(): Promise<AutosavedProject | null>;
	emb_autosave_clear(): Promise<null>;
	emb_library(): Promise<SavedGroup[]>;
	/** What went wrong when "My blocks" were read (#305): a message for the user, or null. */
	emb_library_problem(language: Language): Promise<{ message: string } | null>;
	emb_library_add(name: string, blocks: Project): Promise<SavedGroup>;
	emb_library_rename(id: string, name: string): Promise<null>;
	emb_library_remove(id: string): Promise<null>;
	emb_library_export(language: Language): Promise<string | null>;
	emb_library_import(language: Language): Promise<number | null>;
	emb_ports(): Promise<Port[]>;
	emb_libraries_installed(language: Language): Promise<InstalledLibrary[]>;
	emb_libraries_search(query: string, language: Language): Promise<RegistryLibrary[]>;
	emb_library_install(name: string, version: string, language: Language): Promise<LibraryChange>;
	emb_library_uninstall(name: string, language: Language): Promise<LibraryChange>;
	emb_board_packages(language: Language): Promise<BoardPackage[]>;
	emb_board_package_install(id: string, language: Language): Promise<BoardPackageChange>;
	emb_board_package_cancel(): Promise<void>;
	emb_board_package_progress(): Promise<{ bytes: number }>;
	emb_board_package_remove(id: string, language: Language): Promise<LibraryChange>;
	emb_wifi_setup(
		port: string,
		name: string,
		password: string,
		boardId: string,
		language: Language,
		mayUploadFirmware: boolean
	): Promise<WifiSetup>;
	emb_bluetooth_search(language: Language): Promise<BluetoothSearch>;
	emb_bluetooth_module(
		port: string,
		boardId: string,
		module: BluetoothModule | null,
		language: Language,
		mayUploadFirmware: boolean,
	): Promise<ModuleSetup>;
	emb_build(project: Project, language: Language): Promise<Outcome>;
	emb_upload(project: Project, port: string, language: Language): Promise<Outcome>;
	emb_set_title(title: string): Promise<void>;
	emb_live_start(
		project: Project,
		port: string,
		language: Language,
		mayUploadFirmware: boolean,
		mayChangeBoardPassword: boolean
	): Promise<{ ok: boolean; message?: string }>;
	/** ok false: the blocks cannot run yet (half-built); the board keeps the previous ones. */
	emb_live_update(project: Project): Promise<{ ok: boolean; message?: string; blockIds?: string[] } | undefined>;
	emb_live_stop(): Promise<void>;
	emb_live_pause(paused: boolean): Promise<void>;
	emb_live_step(): Promise<void>;
	emb_live_state(): Promise<LiveSnapshot>;
	emb_sim_state(): Promise<SimState | null>;
	emb_sim_input(...input: SimInput): Promise<void>;
	emb_monitor_open(port: string, baud: number, language: Language): Promise<{ ok: boolean; message?: string; details?: string }>;
	emb_monitor_send(line: string): Promise<void>;
	emb_monitor_close(): Promise<void>;
	emb_monitor_state(): Promise<MonitorState>;
}

declare global {
	// An interface, not a type: it merges the host functions into the global Window.
	// eslint-disable-next-line @typescript-eslint/no-empty-object-type
	interface Window extends Partial<HostFunctions> {}
}

export class HostMissingError extends Error {
	constructor() {
		super("native host not available");
	}
}

function host<K extends keyof HostFunctions>(name: K): HostFunctions[K] {
	const fn = window[name];
	if (typeof fn !== "function") throw new HostMissingError();
	return fn as HostFunctions[K];
}

export const hasHost = (): boolean => typeof window.emb_hello === "function";

export const bridge = {
	hello: () => host("emb_hello")(),
	settings: () => host("emb_settings")(),
	saveSettings: (settings: Settings) => host("emb_save_settings")(settings),
	/** Opens a page of the project's GitHub repository in the browser (the host refuses any other). */
	openUrl: (url: string) => host("emb_open_url")(url),
	/**
	 * Same, rejected with `notOpened` (a message written for the child, shown like the host's own)
	 * when the browser could not be started: the host answers false then, and a resolved promise
	 * looked like success (audit #304).
	 */
	openPage: async (url: string, notOpened: string): Promise<void> => {
		if (!(await bridge.openUrl(url))) return Promise.reject(notOpened);
	},
	/** Windows: downloads and starts the installer of a release, then the program closes. False elsewhere. */
	installUpdate: (url: string, language: Language) => host("emb_install_update")(url, language),
	/** Closes the program (after an update started: the installer waits for it). */
	quit: () => host("emb_quit")(),
	/** Mac with an Apple chip: Rosetta, needed by the board compilers, is missing (never true elsewhere, or before 1.3.2). */
	rosettaState: async (language: Language): Promise<{ missing: boolean; message: string }> => {
		const state = window.emb_rosetta_state;
		return typeof state === "function" ? state(language) : { missing: false, message: "" };
	},
	/** Installs Rosetta (macOS asks for the administrator password). */
	installRosetta: async (language: Language): Promise<{ ok: boolean; message: string }> => {
		const install = window.emb_rosetta_install;
		if (typeof install !== "function") throw new HostMissingError();
		return install(language);
	},
	/** Rewrites C++, Python or JavaScript code in another of these languages (never fails). */
	convert: (code: string, from: string, to: string) => host("emb_convert")(code, from, to),
	generate: (project: Project) => host("emb_generate")(project),
	/** One C++ sketch: "My code" first, then the code of the blocks (start of the expert C++ mode). */
	expertSketch: (project: Project) => host("emb_expert_sketch")(project),
	/** Functions and variables of a "My code" file, found by the core (never fails). */
	codeDeclarations: (language: string, code: string) => host("emb_code_declarations")(language, code),
	/** Components to wire, computed by the core from the blocks (core/include/emboite/wiring.hpp). */
	wiring: async (project: Project, language: Language) => checkWiring(await host("emb_wiring")(project, language)),
	/** Saves a PNG (base64 or data URL) where the user chooses; resolves to the file, or null when cancelled. */
	saveImage: (name: string, png: string, language: Language) => host("emb_save_image")(name, png, language),
	open: async (language: Language) => checkOpened("emb_open", await host("emb_open")(language)),
	/** Project given to the program (dropped on its icon); null when none or an older host. */
	startupProject: async (language: Language): Promise<OpenAnswer | null> =>
		typeof window.emb_startup_project === "function"
			? checkOpened("emb_startup_project", await window.emb_startup_project(language))
			: null,
	/** Opens the project the last open call found to come from a newer version (the user accepted). */
	openAnyway: async (language: Language): Promise<OpenedProject> => {
		const opened = checkOpened("emb_open_anyway", await host("emb_open_anyway")(language));
		if (!opened || isNewerProject(opened)) throw new HostAnswerError("emb_open_anyway");
		return opened;
	},
	/** Empty path: ask where to save. Resolves to the saved path, or null when cancelled. */
	save: (project: Project, path: string, language: Language, thumbnail: string | null = null) =>
		host("emb_save")(project, path, language, thumbnail),
	recent: () => host("emb_recent")(),
	/** Rejects when the host answers without a project (it rejects itself when the file cannot be read). */
	openRecent: async (path: string, language: Language): Promise<OpenAnswer> => {
		const opened = checkOpened("emb_open_recent", await host("emb_open_recent")(path, language));
		if (!opened) throw new HostAnswerError("emb_open_recent");
		return opened;
	},
	/** Keeps a copy of the project until it is saved (path: where it was saved, or empty). */
	autosave: (project: Project, path: string) => host("emb_autosave")(project, path),
	autosaved: async () => checkAutosaved(await host("emb_autosaved")()),
	autosaveClear: () => host("emb_autosave_clear")(),
	library: async () => checkLibrary(await host("emb_library")()),
	/** Async: a missing host function then rejects instead of throwing at the call. */
	libraryProblem: async (language: Language) => checkLibraryProblem(await host("emb_library_problem")(language)),
	libraryAdd: async (name: string, blocks: Project) => checkSavedGroup(await host("emb_library_add")(name, blocks)),
	libraryRename: (id: string, name: string) => host("emb_library_rename")(id, name),
	libraryRemove: (id: string) => host("emb_library_remove")(id),
	/** Resolves to the written file, or null when cancelled. */
	libraryExport: (language: Language) => host("emb_library_export")(language),
	/** Resolves to the number of groups added, or null when cancelled. */
	libraryImport: (language: Language) => host("emb_library_import")(language),
	ports: async () => checkPorts(await host("emb_ports")()),
	/** Arduino libraries installed on this computer (library manager). */
	librariesInstalled: (language: Language) => host("emb_libraries_installed")(language),
	/** Libraries of the Arduino registry (downloads the list at the first search). */
	librariesSearch: (query: string, language: Language) => host("emb_libraries_search")(query, language),
	/** Empty version: the latest one. */
	libraryInstall: (name: string, version: string, language: Language) => host("emb_library_install")(name, version, language),
	libraryUninstall: (name: string, language: Language) => host("emb_library_uninstall")(name, language),
	/** The optional board packages, installed or not, with their sizes. */
	boardPackages: (language: Language) => host("emb_board_packages")(language),
	/** Downloads and installs a board package (can take long: about 2 GB for the ESP32). */
	boardPackageInstall: (id: string, language: Language) => host("emb_board_package_install")(id, language),
	/** Stops the install under way, whatever it is doing (the install then answers `cancelled`). */
	boardPackageCancel: () => host("emb_board_package_cancel")(),
	/** Bytes written to the disk so far by the install under way (downloads, then files unpacked). */
	boardPackageProgress: () => host("emb_board_package_progress")(),
	/** Removes a board package and the archives only it used. */
	boardPackageRemove: (id: string, language: Language) => host("emb_board_package_remove")(id, language),
	/**
	 * Saves the home Wi-Fi on the board over its USB port (empty name: forget it). `mayUploadFirmware`:
	 * the user agreed to replace the board's program with the Live firmware (issue #306).
	 */
	wifiSetup: (
		port: string,
		name: string,
		password: string,
		boardId: string,
		language: Language,
		mayUploadFirmware = false
	) => host("emb_wifi_setup")(port, name, password, boardId, language, mayUploadFirmware),
	/** Bluetooth boards around the computer (about 8 seconds). */
	bluetoothSearch: (language: Language) => host("emb_bluetooth_search")(language),
	/**
	 * Saves the pins of an HC-05 / HC-06 module on the board over its USB port (null: forget it).
	 * `mayUploadFirmware`: the user agreed to replace the board's program with the Live firmware (issue #306).
	 */
	bluetoothModule: (
		port: string,
		boardId: string,
		module: BluetoothModule | null,
		language: Language,
		mayUploadFirmware = false
	) => host("emb_bluetooth_module")(port, boardId, module, language, mayUploadFirmware),
	build: (project: Project, language: Language) => host("emb_build")(project, language),
	upload: (project: Project, port: string, language: Language) => host("emb_upload")(project, port, language),
	setTitle: (title: string) => host("emb_set_title")(title),
	/**
	 * `mayUploadFirmware`: the user agreed to replace the board's program with the Live firmware.
	 * `mayChangeBoardPassword`: the user agreed that the project's Wi-Fi password is saved on the board.
	 */
	liveStart: (
		project: Project,
		port: string,
		language: Language,
		mayUploadFirmware = false,
		mayChangeBoardPassword = false
	) => host("emb_live_start")(project, port, language, mayUploadFirmware, mayChangeBoardPassword),
	liveUpdate: (project: Project) => host("emb_live_update")(project),
	liveStop: () => host("emb_live_stop")(),
	/** Step-by-step mode: pause the blocks (true) or let them run (false). */
	livePause: (paused: boolean) => host("emb_live_pause")(paused),
	/** Paused: runs one more block. */
	liveStep: () => host("emb_live_step")(),
	liveState: async () => checkLiveSnapshot(await host("emb_live_state")()),
	/** The virtual board of the simulation (Live mode on the "sim:" port), null before the first start. */
	simState: async () => checkSimState(await host("emb_sim_state")()),
	/** A button pressed, a slider moved, a phone message on the virtual board. */
	simInput: (...input: SimInput) => host("emb_sim_input")(...input),
	monitorOpen: (port: string, baud: number, language: Language) => host("emb_monitor_open")(port, baud, language),
	monitorSend: (line: string) => host("emb_monitor_send")(line),
	monitorClose: () => host("emb_monitor_close")(),
	monitorState: () => host("emb_monitor_state")(),
};
