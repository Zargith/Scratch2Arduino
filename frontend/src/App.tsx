import {
	ActionIcon,
	AppShell,
	Button,
	Card,
	Code,
	Group,
	Loader,
	LoadingOverlay,
	Menu,
	Modal,
	SegmentedControl,
	Select,
	Stack,
	Text,
	TextInput,
	Tooltip,
} from "@mantine/core";
import {
	IconArrowsMaximize,
	IconArrowsMinimize,
	IconBluetooth,
	IconCheck,
	IconDeviceFloppy,
	IconFile,
	IconFilePlus,
	IconFolderOpen,
	IconHelp,
	IconHistory,
	IconPlayerPause,
	IconPlayerPlay,
	IconPlayerTrackNext,
	IconPlayerStop,
	IconPlugConnected,
	IconRefresh,
	IconSchool,
	IconBooks,
	IconSettings,
	IconTerminal2,
	IconUpload,
	IconWifi,
} from "@tabler/icons-react";
import { useMediaQuery } from "@mantine/hooks";
import { useCallback, useEffect, useMemo, useRef, useState } from "react";

import {
	bridge,
	hasHost,
	HostMissingError,
	type BoardPackage,
	type Outcome,
	type Port,
	type Settings as SavedSettings,
	type SimInput,
	type SimState,
	type WiringPlan,
} from "@/bridge";
import { boards, defaultBoardId, findBoard, type Language } from "@/catalog";
import type { UserDeclaration } from "@/blocks/definitions";
import { HoverNames } from "@/HoverNames";
import { CodeView, type CodeTab } from "@/CodeView";
import { Editor, type EditorHandle } from "@/Editor";
import { type DocPath, docsHome, tutorialFor } from "@/docs";
import { describeError } from "@/describeError";
import { HostAnswerError } from "@/payloads";
import { exampleProject, examples, type Example } from "@/examples";
import { FoldButton } from "@/FoldButton";
import { Gallery } from "@/Gallery";
import { ArduinoLibraries } from "@/ArduinoLibraries";
import { Library } from "@/Library";
import { LiveWiring } from "@/LiveWiring";
import { ProjectWiring } from "@/ProjectWiring";
import { BluetoothDialog } from "@/BluetoothDialog";
import { BoardPackageDialog, needsPackage } from "@/BoardPackages";
import {
	bluetoothPort,
	bluetoothPorts,
	isBluetoothPort,
	reachableByBluetooth,
	rememberBoard,
	rememberedBoards,
} from "@/bluetooth";
import type { SavedGroup } from "@/myBlocks";
import logo from "@/logo.png";
import { SerialMonitor } from "@/SerialMonitor";
import { Settings } from "@/Settings";
import { isSimPort, SIM_PORT, simParts, usesPhone } from "@/simulation";
import { SimBoard } from "@/SimBoard";
import { Simulator } from "@/Simulator";
import { useSavedColorScheme } from "@/theme/colorScheme";
import { useLiveSession } from "@/hooks/useLiveSession";
import { useProjectIO } from "@/hooks/useProjectIO";
import { useUpdater } from "@/hooks/useUpdater";
import { setHostSystem } from "@/updates";
import { Tour } from "@/tour/Tour";
import { melodyCode, PROJECT_NAME, steps as tourSteps, type TourContext, type TourStep } from "@/tour/steps";
import { Tutorials } from "@/Tutorials";
import { UnsavedChanges } from "@/UnsavedChanges";
import { WifiDialog } from "@/WifiDialog";
import { hasWifi, isWifiPort, rememberAddress, rememberedAddresses, wifiPort, wifiPorts } from "@/wifi";
import { Sparkline } from "@/Sparkline";
import { StatusBanner, type Status } from "@/StatusBanner";
import { codeThumbnail } from "@/thumbnail";
import { choosePort, detectedBoard } from "@/ports";
import {
	isScript,
	isStarterCode,
	isStarterUserCode,
	programNames,
	programSwitch,
	starterCode,
	starterUserCode,
	type CodeProblem,
} from "@/program";
import { detectLanguage, translate, type MessageKey } from "@/i18n";
import {
	emptyProject,
	projectToWorkspace,
	withProgram,
	withLibraries,
	withUserCode,
	workspaceToProject,
	type ProgramLanguage,
	type Project,
	type ProjectLibrary,
	type UserCode,
	type WorkspaceState,
} from "@/project/convert";

/** Name of a text language in messages ("C++", "Python"...). */
const programName = (program: ProgramLanguage, blocks: string): string =>
	program === "blocks" ? blocks : programNames[program];

const starterProject = (name: string): Project => ({
	...emptyProject(name, defaultBoardId),
	scripts: [{ x: 40, y: 40, blocks: [{ id: "start", type: "events_when_program_starts" }] }],
});

/** "Ctrl+S", or "⌘S" on a Mac. */
function shortcut(key: string): string {
	return /Mac|iPhone|iPad/.test(navigator.platform) ? `⌘${key}` : `Ctrl+${key}`;
}


/**
 * The blocks the status message talks about, once each (audit #324): every faulty block of a failed
 * Check, but only the first warning's block, as only the first warning is shown.
 */
function messageBlocks(outcome: Outcome): string[] {
	const ids = outcome.ok ? (outcome.warningBlockIds ?? []).slice(0, 1) : (outcome.blockIds ?? []);
	return [...new Set(ids.filter((id) => id !== ""))];
}

/** Id of the title of the My blocks notice: it names the card for screen readers. */
const LIBRARY_NOTICE_TITLE = "library-notice-title";

export function App() {
	const [language, setLanguage] = useState<Language>(detectLanguage);
	// The page says its language: screen readers and voices read English with English rules (audit #211).
	useEffect(() => {
		document.documentElement.lang = language;
	}, [language]);
	const t = useCallback(
		(key: MessageKey, params?: Record<string, string>) => translate(language, key, params),
		[language]
	);
	/** The latest `t`, for callbacks that must keep one identity (read once, or passed to effects). */
	const latestT = useRef(t);
	latestT.current = t;

	const editor = useRef<EditorHandle>(null);
	const [editorKey, setEditorKey] = useState(0);
	const initialState = useRef<WorkspaceState>(projectToWorkspace(starterProject("")));
	/**
	 * True from the moment a new Editor is asked for until it is mounted: `editor.current` is still the
	 * old one then, and saving it would put its blocks over those just prepared (audit #320).
	 */
	const remounting = useRef(false);
	/** The blocks on screen, or the ones about to be (an Editor being replaced). */
	const workspaceNow = useCallback(
		(): WorkspaceState => (remounting.current ? initialState.current : (editor.current?.save() ?? initialState.current)),
		[]
	);
	const initialValues = useRef<Record<string, number>>({});

	/** Blocks view, or code view (the code of the blocks and "My code"). */
	const [view, setView] = useState<"blocks" | "code">("blocks");
	const [codeTab, setCodeTab] = useState<CodeTab>("blocks");
	/** Shown over the window while a view is prepared ("Converting the blocks to code..."). */
	const [loading, setLoading] = useState<string | null>(null);
	/** The code of the blocks, for the code view. */
	const [blocksCode, setBlocksCode] = useState("");
	/** "My code": a state for its language, a ref for its text (the editor reports every key). */
	const [userCode, setUserCode] = useState<UserCode | null>(null);
	const userCodeRef = useRef<UserCode | null>(null);
	/** Its functions and variables, as blocks of the "My code" category. */
	const [declarations, setDeclarations] = useState<UserDeclaration[]>([]);
	/** Counts the "My code" scans: an older one (another project) never fills the palette. */
	const declarationsRequest = useRef(0);
	/** Mistakes of the last Check, Upload or Live: in "My code", and in an expert program. */
	const [userProblems, setUserProblems] = useState<CodeProblem[]>([]);
	const [programProblems, setProgramProblems] = useState<CodeProblem[]>([]);
	/** Language of the program: blocks, or code typed in the code editor (expert mode). */
	const [program, setProgram] = useState<ProgramLanguage>("blocks");
	/** The code of a text program: a ref, not a state, as the code editor reports every key. */
	const codeRef = useRef("");
	/** True once the user typed in the code: switching language then asks before replacing it. */
	const codeEdited = useRef(false);
	/** The expert program typed before going back to the blocks: offered again when coming back. */
	const lastExpert = useRef<{ language: ProgramLanguage; code: string } | null>(null);
	const [helpShown, setHelpShown] = useState(false);

	const [name, setName] = useState(() => translate(detectLanguage(), "project.untitled"));
	const [boardId, setBoardId] = useState(defaultBoardId);
	/** Optional board packages (ESP32...), null until read from the host. */
	const [boardPackages, setBoardPackages] = useState<BoardPackage[] | null>(null);
	/** A board whose package is offered for installation (dialog open), or null. */
	const [packageAsked, setPackageAsked] = useState<string | null>(null);
	/** Boards already offered once in this session when they were chosen (no nagging). */
	const offeredBoards = useRef(new Set<string>());
	/** What to do once the package is installed (Check, Upload or Live clicked before). */
	const afterPackage = useRef<(() => void) | null>(null);
	/** Narrow window: the Live, Check and Upload buttons show only their icon so that nothing overflows. */
	const compact = useMediaQuery("(max-width: 1600px)") ?? false;
	const [ports, setPorts] = useState<Port[]>([]);
	const [port, setPort] = useState<string | null>(null);
	/** The chosen port and board, read by the port detection (which keeps a stable identity). */
	const choice = useRef({ port: null as string | null, boardId: defaultBoardId });
	choice.current = { port, boardId };
	/** Addresses of boards found on the home Wi-Fi (ESP32), offered as ports. */
	const [wifiAddresses, setWifiAddresses] = useState<string[]>(rememberedAddresses);
	const [wifiShown, setWifiShown] = useState(false);
	/** Boards found by a Bluetooth search (ESP32), offered as ports. */
	const [bluetoothBoards, setBluetoothBoards] = useState(rememberedBoards);
	const [bluetoothShown, setBluetoothShown] = useState(false);
	const [busy, setBusy] = useState(false);
	const [status, setStatus] = useState<Status | null>(null);
	/** Simulation (Live mode on the virtual board): what it shows, and the components of the blocks. */
	const [simState, setSimState] = useState<SimState | null>(null);
	const [simPlan, setSimPlan] = useState<WiringPlan | null>(null);
	/** The virtual board's panel (at the bottom) takes most of the window. */
	const [boardExpanded, setBoardExpanded] = useState(false);
	/** The virtual board's panel folded to its title bar (the board keeps running). */
	const [boardFolded, setBoardFolded] = useState(false);
	/** The live values card folded to its title bar (it stays within reach). */
	const [valuesFolded, setValuesFolded] = useState(false);
	/** The blocks use the Phone blocks: the virtual phone is shown. */
	const [simPhone, setSimPhone] = useState(false);
	/** The wiring hints of this Live session were closed by the user. */
	const [wiringClosed, setWiringClosed] = useState(false);
	const [monitorShown, setMonitorShown] = useState(false);
	const [galleryShown, setGalleryShown] = useState(false);
	const [settingsShown, setSettingsShown] = useState(false);
	const [settings, setSettings] = useState<SavedSettings>({ language: "", checkUpdates: true, theme: "" });
	useSavedColorScheme(settings.theme);
	/** Installed version, told by the host ("" outside the application). */
	const [version, setVersion] = useState("");
	/** Mac with an Apple chip without Rosetta: why the board compilers cannot run (null: hidden). */
	const [rosetta, setRosetta] = useState<string | null>(null);
	/** Why "My blocks" are shown empty or partial (#305): stays until the child closes it. */
	const [libraryNotice, setLibraryNotice] = useState<string | null>(null);
	const [installingRosetta, setInstallingRosetta] = useState(false);
	/** Page of the Tutorials panel, null when it is closed. */
	const [tutorialPage, setTutorialPage] = useState<DocPath | null>(null);
	/** The example being edited: its wiring diagram stays one click away. */
	const [example, setExample] = useState<Example | null>(null);
	const [wiringShown, setWiringShown] = useState(false);
	const [library, setLibrary] = useState<SavedGroup[]>([]);
	const [libraryShown, setLibraryShown] = useState(false);
	/** Arduino libraries of the project (library manager), installed by the Build when missing. */
	const [projectLibraries, setProjectLibraries] = useState<ProjectLibrary[]>([]);
	const [librariesShown, setLibrariesShown] = useState(false);
	/** Unsaved work found at start-up, offered back to the user. */
	/** Interactive tutorial: the step shown, null when it is closed. */
	const [tourStep, setTourStep] = useState<number | null>(null);
	/** Changes of the blocks, counted while the tutorial is open (its steps look at the project). */
	const [tourEdits, setTourEdits] = useState(0);
	/** Blocks locked by each step of the tutorial already passed (index = step). */
	const [tourLocks, setTourLocks] = useState<string[][]>([]);
	const lockedBlocks = useMemo(() => tourLocks.flat(), [tourLocks]);
	/** Successful checks and uploads: a step of the tutorial waits for one. */
	const [checks, setChecks] = useState(0);

	/** The blocks of the project (still kept while the program is written as text). */
	const currentBlocks = useCallback(
		(): Project =>
			workspaceToProject(workspaceNow(), {
				name,
				board: boardId,
				initialValues: initialValues.current,
			}),
		[name, boardId, workspaceNow]
	);

	const currentProject = useCallback(
		(): Project =>
			withLibraries(withUserCode(withProgram(currentBlocks(), program, codeRef.current), userCodeRef.current), projectLibraries),
		[currentBlocks, program, projectLibraries]
	);

	/** Shows the program of an opened project: its blocks, and its code when written as text. */
	const loadProgram = useCallback((project: Project) => {
		const language = project.language ?? "blocks";
		setProgram(language);
		codeRef.current = language === "blocks" ? "" : (project.code ?? "");
		codeEdited.current = language !== "blocks";
		userCodeRef.current = project.userCode ? { ...project.userCode } : null;
		setUserCode(userCodeRef.current);
		setProjectLibraries(project.libraries ?? []);
		setUserProblems([]);
		setProgramProblems([]);
		setView(language === "blocks" ? "blocks" : "code");
		setCodeTab("blocks");
		setDeclarations([]);
		const request = ++declarationsRequest.current;
		const found = project.userCode;
		if (found && hasHost()) {
			bridge
				.codeDeclarations(found.language, found.code)
				.then((list) => {
					if (request === declarationsRequest.current) setDeclarations(list);
				})
				.catch((error: unknown) => {
					// The palette stays without these functions: said, not left to look like a missing feature.
					if (request === declarationsRequest.current && !(error instanceof HostMissingError)) {
						const text = latestT.current;
						setStatus({ kind: "error", message: text("status.declarations_unread", { message: describeError(error, text) }) });
					}
				});
		}
	}, []);

	const fail = useCallback(
		(error: unknown) => {
			if (error instanceof HostMissingError) setStatus({ kind: "info", message: t("status.no_host") });
			else if (error instanceof HostAnswerError) setStatus({ kind: "error", message: t("status.host_answer"), details: error.fn });
			// The host rejects with a message already written for the user; anything else is told in words.
			else setStatus({ kind: "error", message: describeError(error, t) });
		},
		[t]
	);
	// A promise nobody caught (a Blockly callback, a forgotten call): said, not silent (audit #321).
	useEffect(() => {
		const onRejection = (event: PromiseRejectionEvent) => {
			fail(event.reason);
		};
		window.addEventListener("unhandledrejection", onRejection);
		return () => window.removeEventListener("unhandledrejection", onRejection);
	}, [fail]);
	const liveMode = useLiveSession({
		editor,
		currentProject,
		t,
		fail,
		inform: (message) => setStatus({ kind: "info", message }),
		refresh: (message) => setStatus((current) => (current?.kind === "info" ? { kind: "info", message } : current)),
		showOutput: () => setMonitorShown(true),
		onFailed: (snapshot) => {
			setStatus({ kind: "error", message: snapshot.message ?? "", details: snapshot.details });
			editor.current?.highlight(snapshot.problems ?? []);
			checkRosetta();
			if (snapshot.line) showProblems([{ line: snapshot.line, message: snapshot.message ?? "", file: snapshot.file }]);
		},
		onNeedsFirmware: (message) => setFirmwareAsk(message),
		onNeedsPassword: (message) => setPasswordAsk(message),
	});
	const { live } = liveMode;
	/** True while the chosen port is in use (Live, Check, Upload): a port detection then leaves it. */
	const portLocked = useRef(false);
	portLocked.current = live || busy || liveMode.starting;
	const projectIO = useProjectIO({
		currentProject,
		thumbnail: async (project) =>
			program === "blocks" ? ((await editor.current?.thumbnail().catch(() => null)) ?? null) : codeThumbnail(project.code ?? ""),
		display: (project) => displayProject(project),
		onFirstStart: () => setTutorialPage(docsHome),
		language,
		t,
		fail,
		setStatus,
	});
	const { path, dirty, markDirty, readyToClose, forgetDiscard } = projectIO;
	/** A change made on the virtual board (a button held, a slider moved): stable, the diagram keeps it. */
	const simInput = useCallback((...input: SimInput) => void bridge.simInput(...input).catch(fail), [fail]);

	/** Recreate the editor from a project (open, new) or from the current blocks (language). */
	const reload = useCallback((state: WorkspaceState) => {
		initialState.current = state;
		remounting.current = true;
		setEditorKey((key) => key + 1);
	}, []);

	// The new Editor is mounted (its ref set before this effect runs): saving reads it again.
	useEffect(() => {
		remounting.current = false;
	}, [editorKey]);

	// A board without Wi-Fi cannot use a Wi-Fi port: back to the first USB port.
	useEffect(() => {
		if (!hasWifi(boardId) && isWifiPort(port)) setPort(ports[0]?.address ?? SIM_PORT);
		if (!reachableByBluetooth(boardId) && port?.startsWith("bt:")) setPort(ports[0]?.address ?? SIM_PORT);
	}, [boardId, port, ports]);

	/**
	 * Looks for the plugged-in boards. A failed detection (arduino-cli missing...) is only told when
	 * the child asked for it (`byUser`: the refresh button), never at start-up (audit #323): errors
	 * show at Check, Upload or Live. An error is not "no board": the list and the chosen port stay.
	 */
	const refreshPorts = useCallback(async (byUser = false) => {
		if (!hasHost()) return;
		let found: Port[];
		try {
			found = await bridge.ports();
		} catch (error) {
			if (byUser) fail(error);
			return;
		}
		setPorts(found);
		// While Live runs or a Check / Upload is under way, the chosen port and board stay (a USB
		// port replaced by the virtual board would drive the simulation while the real board runs).
		if (portLocked.current) return;
		// Changes the child did not make are told (audit #191): a board plugged in instead of the
		// chosen one, a cable pulled out.
		const { port: nextPort, lost } = choosePort(choice.current.port, found);
		const { boardId: nextBoard, replaced } = detectedBoard(choice.current.boardId, found, nextPort);
		setPort(nextPort);
		setBoardId(nextBoard);
		const notices = [
			lost ? t("status.port_lost", { port: lost }) : "",
			// Not at start-up (no port chosen yet): the first detection only sets the default.
			replaced && choice.current.port !== null
				? t("status.board_detected", {
						board: findBoard(nextBoard)?.name ?? nextBoard,
						previous: findBoard(replaced)?.name ?? replaced,
					})
				: "",
		].filter(Boolean);
		if (notices.length > 0) setStatus({ kind: "info", message: notices.join(" ") });
	}, [fail, t]);


	useEffect(() => {
		if (!hasHost()) return;
		const file = path === "" ? name : path.split(/[\\/]/).pop() ?? name;
		void bridge.setTitle(`${dirty ? "* " : ""}${file} - ${t("app.title")}`).catch(() => undefined);
	}, [name, path, dirty, t]);

	const switchLanguage = (next: Language) => {
		if (next === language) return;
		initialState.current = workspaceNow();
		remounting.current = true;
		// A project still named "My project" follows the language.
		setName((current) => (current === translate(language, "project.untitled") ? translate(next, "project.untitled") : current));
		setLanguage(next);
		setEditorKey((key) => key + 1);
	};
	const switchLanguageRef = useRef(switchLanguage);
	switchLanguageRef.current = switchLanguage;

	/** Applies and saves the settings (outside the application they only last until it closes). */
	const changeSettings = (next: SavedSettings) => {
		setSettings(next);
		// A failed save is told: otherwise the settings silently come back at the next start (#190).
		// The host answers false when the file could not be written (audit #304).
		if (hasHost())
			void bridge
				.saveSettings(next)
				.then((saved) => {
					if (saved === false) fail(t("settings.save_failed"));
				})
				.catch(fail);
	};

	// Once, at start-up: the host tells the system language. Later language changes are the
	// user's (the FR/EN switch) and must not be overridden.
	/** The latest list, for an action started again right after an install (older renders see the old one). */
	const boardPackagesRef = useRef(boardPackages);
	boardPackagesRef.current = boardPackages;
	const refreshBoardPackages = useCallback(async (quiet = false) => {
		if (!hasHost()) return;
		let list: BoardPackage[] = boardPackagesRef.current ?? [];
		try {
			list = await bridge.boardPackages(language);
		} catch (error) {
			// arduino-cli missing, most often: the last list is kept, and the reason told.
			if (!quiet && !(error instanceof HostMissingError)) setStatus({ kind: "error", message: t("status.packages_unread", { message: describeError(error, t) }) });
		}
		boardPackagesRef.current = list;
		setBoardPackages(list);
	}, [language, t]);
	useEffect(() => {
		void refreshBoardPackages(true); // at start-up: arduino-cli missing is explained by Check, not by a banner
	}, [refreshBoardPackages]);
	// A board chosen (in the list, by an opened project or example, or detected on a port) whose
	// package is not installed: offer it once, with its size. The board stays chosen either way.
	useEffect(() => {
		if (!needsPackage(boardPackages, boardId) || offeredBoards.current.has(boardId)) return;
		offeredBoards.current.add(boardId);
		afterPackage.current = null;
		setPackageAsked(boardId);
	}, [boardId, boardPackages]);
	/** True (and the package offered) when the board cannot be used before its package is installed. */
	const packageMissing = (then: () => void) => {
		if (!needsPackage(boardPackagesRef.current, boardId)) return false;
		afterPackage.current = then;
		setPackageAsked(boardId);
		return true;
	};

	const updater = useUpdater({ language, t, fail });
	const { update } = updater;
	const startup = useRef({ fail, refreshPorts, checkUpdates: updater.check });
	useEffect(() => {
		if (!hasHost()) return;
		void bridge
			.hello()
			.then(async (info) => {
				switchLanguageRef.current(info.language);
				setVersion(info.version);
				setHostSystem(info.system);
				void bridge
					.rosettaState(info.language)
					.then((state) => setRosetta(state.missing ? state.message : null))
					.catch(() => undefined);
				// My blocks shown empty or partial are explained, never silently (#305), in the user's language.
				void bridge
					.libraryProblem(info.language)
					.then((problem) => setLibraryNotice(problem?.message ?? null))
					.catch(() => undefined);
				const saved = await bridge.settings().catch(() => null);
				if (!saved) return;
				setSettings(saved);
				// In the background: the editor is usable at once, and no network is no problem.
				if (saved.checkUpdates) startup.current.checkUpdates(info.version);
			})
			.catch(startup.current.fail);
		void startup.current.refreshPorts();
	}, []);

	/** Live must not go on with blocks that are no longer on screen (audit #284). */
	const leaveLive = () => {
		if (live || liveMode.starting) void liveMode.stop();
	};

	const newProject = () => {
		if (!projectIO.mayReplace()) return;
		leaveLive();
		setGalleryShown(false);
		const untitled = t("project.untitled");
		initialValues.current = {};
		setName(untitled);
		projectIO.reset();
		setStatus(null);
		setExample(null);
		loadProgram(starterProject(untitled));
		reload(projectToWorkspace(starterProject(untitled)));
	};

	/** Starts the interactive tutorial on a new project (the current one is kept if the user says no). */
	const startTour = () => {
		if (!projectIO.mayReplace()) return;
		leaveLive();
		setGalleryShown(false);
		setTutorialPage(null);
		const projectName = PROJECT_NAME[language];
		initialValues.current = {};
		setName(projectName);
		projectIO.reset();
		setStatus(null);
		setExample(null);
		loadProgram(starterProject(projectName));
		reload(projectToWorkspace(starterProject(projectName)));
		if (view === "code") void showBlocksView();
		setTourEdits(0);
		setTourLocks([]);
		setTourStep(0);
	};

	/**
	 * Next: the blocks that made the step right are locked, so that a wrong move cannot undo it
	 * and block the next steps. Back: the steps from the one shown again are unlocked.
	 */
	const changeTourStep = (next: number) => {
		const current = tourStep ?? 0;
		const project = next > current ? currentProject() : null;
		setTourLocks((locks) => {
			const kept = locks.slice(0, Math.min(next, current));
			if (project) kept[current] = tourSteps[current]?.locks?.(project) ?? [];
			return kept;
		});
		setTourStep(next);
	};

	/** The button of a tutorial step: writes the melodie() function in "My code" (C++) and shows it. */
	const tourAction = (action: NonNullable<TourStep["action"]>["run"]) => {
		if (action !== "insert-melody") return;
		const current = userCodeRef.current;
		const kept = current && current.language === "cpp" && !isStarterCode(current.code) && !isStarterUserCode(current.code);
		const code = melodyCode(language);
		userCodeRef.current = { language: "cpp", code: kept ? `${current.code.trimEnd()}\n\n${code}` : code };
		setUserCode(userCodeRef.current);
		setUserProblems([]);
		markDirty();
		void showCodeView("mine");
	};

	const openExample = (chosen: Example) => {
		if (!projectIO.mayReplace()) return;
		setGalleryShown(false);
		const project = exampleProject(chosen, language);
		projectIO.showOpened({ path: "", project });
		setExample(chosen);
		setStatus({ kind: "success", message: t("status.example_opened", { name: project.name }) });
	};

	/** Puts a project in the editor: its name, board, blocks and code. */
	const displayProject = (project: Project) => {
		// First, and alone able to throw on a malformed file: the name, board and program of the
		// project on screen stay its own until the new blocks are ready (audit #320).
		const state = projectToWorkspace(project);
		// The board must not keep running the old blocks under the new ones (audit #284).
		leaveLive();
		initialValues.current = Object.fromEntries(project.variables.map((variable) => [variable.id, variable.initialValue]));
		setName(project.name);
		setBoardId(findBoard(project.board) ? project.board : defaultBoardId);
		setExample(null);
		loadProgram(project);
		reload(state);
	};

	// "My blocks" is shared by all projects: read once, then kept in sync with each change.
	useEffect(() => {
		if (!hasHost()) return;
		bridge
			.library()
			.then(setLibrary)
			.catch((error: unknown) => {
				if (error instanceof HostMissingError) return; // an older host without My blocks: nothing to tell
				const text = latestT.current;
				setStatus({ kind: "error", message: text("status.library_unread", { message: describeError(error, text) }) });
			});
	}, []);

	const saveGroup = async (blocks: Project, groupName: string) => {
		try {
			const added = await bridge.libraryAdd(groupName, blocks);
			setLibrary((groups) => [...groups, added]);
			setStatus({ kind: "success", message: t("status.library_saved", { name: added.name }) });
		} catch (error) {
			fail(error);
		}
	};

	const renameGroup = async (group: SavedGroup, groupName: string) => {
		try {
			await bridge.libraryRename(group.id, groupName);
			setLibrary((groups) => groups.map((candidate) => (candidate.id === group.id ? { ...candidate, name: groupName } : candidate)));
		} catch (error) {
			fail(error);
		}
	};

	const removeGroup = async (group: SavedGroup) => {
		try {
			await bridge.libraryRemove(group.id);
			setLibrary((groups) => groups.filter((candidate) => candidate.id !== group.id));
		} catch (error) {
			fail(error);
		}
	};

	const exportLibrary = async () => {
		try {
			const file = await bridge.libraryExport(language);
			if (file) setStatus({ kind: "success", message: t("status.library_exported", { path: file }) });
		} catch (error) {
			fail(error);
		}
	};

	const importLibrary = async () => {
		try {
			const count = await bridge.libraryImport(language);
			if (count === null) return;
			setLibrary(await bridge.library());
			setStatus({ kind: "success", message: t("status.library_imported", { count: String(count) }) });
		} catch (error) {
			fail(error);
		}
	};

	/** Lets the overlay be painted before a long synchronous step (Blockly building the blocks). */
	const nextFrame = () => new Promise<void>((resolve) => requestAnimationFrame(() => setTimeout(resolve, 0)));

	/** Code view: the code of the blocks is made again, the blocks are kept aside. */
	const showCodeView = async (tab?: CodeTab) => {
		if (tab) setCodeTab(tab);
		if (view === "code") return;
		setLoading(t("view.loading_code"));
		try {
			await nextFrame();
			initialState.current = workspaceNow();
			let made = "";
			if (hasHost()) {
				try {
					made = await bridge.generate(currentBlocks());
				} catch (error) {
					// The view does not change: an empty code page would hide the reason.
					fail(error);
					return;
				}
			}
			setBlocksCode(made);
			setView("code");
		} finally {
			setLoading(null);
		}
	};

	/** Blocks view: "My code" is read again for its palette category, then the blocks are built. */
	const showBlocksView = async () => {
		if (view === "blocks" || program !== "blocks") return;
		setLoading(t("view.loading_blocks"));
		try {
			const mine = userCodeRef.current;
			const request = ++declarationsRequest.current;
			let list: UserDeclaration[] = [];
			if (mine && hasHost()) {
				try {
					list = await bridge.codeDeclarations(mine.language, mine.code);
				} catch (error) {
					if (!(error instanceof HostMissingError))
						setStatus({ kind: "error", message: t("status.declarations_unread", { message: describeError(error, t) }) });
				}
			}
			if (request === declarationsRequest.current) setDeclarations(list);
			await nextFrame();
			setView("blocks");
			await nextFrame(); // the blocks are built while the overlay is shown
		} finally {
			setLoading(null);
		}
	};

	/** Creates, switches or deletes "My code"; typed code is only lost after a confirmation. */
	/** Tells what a conversion did (and which lines are left to the user). */
	const showConverted = (next: Exclude<ProgramLanguage, "blocks">, toCheck: number[]) => {
		setStatus(
			toCheck.length > 0
				? { kind: "info", message: t("status.converted_check", { language: programNames[next], lines: toCheck.join(", ") }) }
				: { kind: "success", message: t("status.converted", { language: programNames[next] }) }
		);
	};

	/** "My code" in another language: typed code is converted (after a yes), an untouched example is replaced. */
	const changeUserLanguage = async (next: Exclude<ProgramLanguage, "blocks"> | null) => {
		const current = userCodeRef.current;
		if (current && next === current.language) return;
		const typed = current !== null && !isStarterCode(current.code) && !isStarterUserCode(current.code);
		let code = next === null ? "" : starterUserCode(next, language);
		if (next === null) {
			if (!window.confirm(t("code.confirm_remove"))) return;
		} else if (current && typed) {
			if (!window.confirm(t("code.confirm_language", { from: programNames[current.language], to: programNames[next] }))) {
				return;
			}
			if (!hasHost()) {
				setStatus({ kind: "info", message: t("status.no_host") });
				return;
			}
			try {
				const converted = await bridge.convert(current.code, current.language, next);
				code = converted.code;
				showConverted(next, converted.toCheck);
			} catch (error) {
				fail(error);
				return;
			}
		}
		userCodeRef.current = next === null ? null : { language: next, code };
		setUserCode(userCodeRef.current);
		setUserProblems([]);
		markDirty();
	};

	/**
	 * Writes the program in another language. The blocks are always kept; typed code is only
	 * replaced or deleted after the user said yes.
	 */
	const switchProgram = async (next: ProgramLanguage) => {
		if (next === program || live) return;
		setProgramProblems([]);
		const typed = codeEdited.current && !isStarterCode(codeRef.current);
		const blocksName = t("program.blocks");
		if (next === "blocks") {
			if (typed && !window.confirm(t("program.confirm_blocks", { language: programName(program, blocksName) }))) return;
			// Kept for this session: going back to the expert mode offers it again.
			lastExpert.current = typed ? { language: program, code: codeRef.current } : null;
			codeRef.current = "";
			setProgram("blocks");
			markDirty();
			setStatus({ kind: "info", message: t("status.program_blocks") });
			return;
		}
		const change = programSwitch(program, codeRef.current, typed);
		if (change.action === "convert") {
			// A program is converted (after a yes when it was typed), never thrown away: also the C++
			// made from the blocks or the code of an opened project.
			if (
				change.confirm &&
				!window.confirm(t("program.confirm_replace", { from: programName(program, blocksName), to: programNames[next] }))
			) {
				return;
			}
			if (!hasHost()) {
				setStatus({ kind: "info", message: t("status.no_host") });
				return;
			}
			try {
				const converted = await bridge.convert(codeRef.current, program, next);
				codeRef.current = converted.code;
				codeEdited.current = change.confirm; // still untouched when the code came from the blocks
				setProgram(next);
				markDirty();
				showConverted(next, converted.toCheck);
			} catch (error) {
				fail(error);
			}
			return;
		}
		if (program === "blocks") initialState.current = workspaceNow();
		const previous = lastExpert.current;
		if (previous && previous.language === next && window.confirm(t("program.confirm_restore", { language: programNames[next] }))) {
			setView("code");
			codeRef.current = previous.code;
			codeEdited.current = true;
			setProgram(next);
			markDirty();
			setStatus({ kind: "info", message: t("status.program_restored") });
			return;
		}
		setView("code");
		let start = starterCode(next, language);
		let fromBlocks = false;
		let toCheck: number[] = [];
		let noConversion = "";
		// The blocks already are a program: with "My code" first (its functions are used by the
		// blocks), it is the best starting point. In C++ as it is, in Python or JavaScript
		// converted from that C++ (no need to go through the C++ mode first).
		if (hasHost()) {
			try {
				const sketch = await bridge.expertSketch(withUserCode(currentBlocks(), userCodeRef.current));
				if (next === "cpp") {
					start = sketch;
				} else {
					const converted = await bridge.convert(sketch, "cpp", next);
					start = converted.code;
					toCheck = converted.toCheck;
				}
				fromBlocks = true;
			} catch (error) {
				// The example is kept, and the status says why it is not the blocks.
				noConversion = describeError(error, t);
			}
		}
		codeRef.current = start;
		codeEdited.current = false;
		setProgram(next);
		markDirty();
		const scriptKey = !fromBlocks
			? "status.program_script"
			: toCheck.length > 0
				? "status.program_script_from_blocks_check"
				: "status.program_script_from_blocks";
		const switched =
			next === "cpp"
				? t(fromBlocks ? "status.program_cpp_from_blocks" : "status.program_cpp")
				: t(scriptKey, { language: programNames[next] });
		setStatus({
			kind: "info",
			message: noConversion ? `${t("status.program_no_conversion", { reason: noConversion })} ${switched}` : switched,
		});
	};

	/** Marks the faulty lines (after Check, Upload or Live): in "My code" or in the expert program. */
	const showProblems = (problems: CodeProblem[] | undefined) => {
		const all = problems ?? [];
		setUserProblems(all.filter((problem) => problem.file === "user"));
		setProgramProblems(all.filter((problem) => problem.file !== "user"));
		if (all.some((problem) => problem.file === "user") && view === "code") setCodeTab("mine");
	};

	const run = async (kind: "build" | "upload") => {
		if (kind === "upload" && isScript(program)) {
			setStatus({ kind: "info", message: t("status.upload_script", { language: programName(program, "") }) });
			return;
		}
		if (kind === "upload" && !port) {
			setStatus({ kind: "info", message: t("status.no_port") });
			return;
		}
		if (packageMissing(() => void run(kind))) return;
		setBusy(true);
		setStatus({ kind: "info", message: t(kind === "build" ? "status.building" : "status.uploading") });
		try {
			const project = currentProject();
			const outcome: Outcome =
				kind === "build" ? await bridge.build(project, language) : await bridge.upload(project, port ?? "", language);
			const warning = outcome.ok ? outcome.warnings?.[0] : undefined;
			setStatus({
				kind: outcome.ok ? (warning ? "info" : "success") : "error",
				message: warning ? `${outcome.message}\n${warning}` : outcome.message,
				details: outcome.details,
				blockIds: program === "blocks" ? messageBlocks(outcome) : [],
			});
			if (outcome.ok) setChecks((count) => count + 1);
			else checkRosetta();
			if (program === "blocks") editor.current?.highlight((outcome.ok ? outcome.warningBlockIds : outcome.blockIds) ?? []);
			showProblems(outcome.problems);
		} catch (error) {
			fail(error);
		} finally {
			setBusy(false);
		}
	};

	/** After a failure: shows the Rosetta notice again when it is still missing (the compiler could not run). */
	const checkRosetta = () => {
		void bridge
			.rosettaState(language)
			.then((state) => setRosetta(state.missing ? state.message : null))
			.catch(() => undefined);
	};

	const installRosetta = async () => {
		setInstallingRosetta(true);
		setStatus({ kind: "info", message: t("rosetta.installing") });
		try {
			const result = await bridge.installRosetta(language);
			setStatus({ kind: result.ok ? "success" : "error", message: result.message });
			if (result.ok) setRosetta(null);
		} catch (error) {
			fail(error);
		} finally {
			setInstallingRosetta(false);
		}
	};

	/** Simulation: the components the blocks use, drawn on the virtual board. */
	const refreshSimPlan = () => {
		const project = currentProject();
		setSimPhone(usesPhone(JSON.stringify(project)));
		void bridge
			.wiring(project, language)
			.then(setSimPlan)
			.catch(() => setSimPlan(null)); // half-built blocks: the parts already drawn stay until the next change
	};
	const simulated = live && isSimPort(port);
	// While the virtual board runs: follow its outputs (faster than the Live panel, for blinking LEDs).
	useEffect(() => {
		if (!simulated) return;
		// Each question starts once the previous one answered, and an answer after Stop is dropped:
		// it would keep a stale board picture (#319).
		let stopped = false;
		let timer: ReturnType<typeof setTimeout> | undefined;
		const poll = () => {
			void bridge
				.simState()
				.then((state) => {
					if (!stopped) setSimState(state);
				})
				.catch(() => undefined)
				.finally(() => {
					if (!stopped) timer = setTimeout(poll, 100);
				});
		};
		timer = setTimeout(poll, 100);
		return () => {
			stopped = true;
			clearTimeout(timer);
		};
	}, [simulated]);

	/** The board needs the Live firmware: the question asked before replacing its program (audit #181). */
	const [firmwareAsk, setFirmwareAsk] = useState<string | null>(null);
	// The agreement is for the board that was asked about: another port or board drops the question.
	useEffect(() => setFirmwareAsk(null), [port, boardId]);
	/** The project saves a Wi-Fi password on the board: the question asked before it is written (SEC-01). */
	const [passwordAsk, setPasswordAsk] = useState<string | null>(null);
	useEffect(() => setPasswordAsk(null), [port, boardId]);
	const toggleLive = async (mayUploadFirmware = false, mayChangeBoardPassword = false) => {
		if (liveMode.starting || busy) return;
		if (live) {
			await liveMode.stop();
			return;
		}
		if (program === "cpp") {
			setStatus({ kind: "info", message: t("status.live_cpp") });
			return;
		}
		if (!port) {
			setStatus({ kind: "info", message: t("status.no_port") });
			return;
		}
		// The virtual board needs no board tools.
		if (!isSimPort(port) && packageMissing(() => void toggleLive(mayUploadFirmware, mayChangeBoardPassword))) return;
		showProblems([]);
		await liveMode.start(async () => {
			const started = await bridge.liveStart(
				currentProject(),
				port,
				language,
				mayUploadFirmware,
				mayChangeBoardPassword
			);
			if (!started.ok) {
				setStatus({ kind: "error", message: started.message ?? "" });
				return false;
			}
			setSimState(null);
			if (isSimPort(port)) refreshSimPlan();
			setWiringClosed(false);
			return true;
		});
	};

	/** Shows the step-by-step buttons: a block program (or blocks with "My code") in Live mode. */
	const canStep = live && program === "blocks";
	const { togglePause: toggleLivePause, step: liveStep, paused: livePaused, snapshot: liveSnapshot } = liveMode;
	// F9 pauses or resumes, F10 runs the next block (as in many debuggers).
	useEffect(() => {
		if (!canStep) return;
		const onKey = (event: KeyboardEvent) => {
			if (event.key === "F9") {
				event.preventDefault();
				toggleLivePause();
			} else if (event.key === "F10") {
				event.preventDefault();
				liveStep();
			}
		};
		document.addEventListener("keydown", onKey);
		return () => document.removeEventListener("keydown", onKey);
	}, [canStep, toggleLivePause, liveStep]);

	/** The language the help window explains: the expert program, or "My code". */
	const helpLanguage: ProgramLanguage = program !== "blocks" ? program : (userCode?.language ?? "cpp");

	const wiringHints = live && !wiringClosed ? (liveSnapshot?.wiring ?? []) : [];
	const liveRows = [
		...Object.entries(liveSnapshot?.variables ?? {}).map(([id, value]) => ({
			key: `var:${id}`,
			label: liveMode.variableNames.get(id) ?? id,
			value,
		})),
		...Object.entries(liveSnapshot?.readings ?? {}).map(([pin, value]) => ({
			key: `pin:${pin}`,
			label: t("live.pin", { pin }),
			value,
		})),
	];

	// The pins held down on the virtual board, as a string: the tutorial is worked out again when
	// they change, not at each answer of the board (#319).
	const pressedPins = JSON.stringify(
		Object.entries(simState?.pressed ?? {})
			.filter(([, held]) => held)
			.map(([pin]) => pin)
			.sort() // the same pins give the same key, whatever the order of the answer
	);
	// What the tutorial's steps look at: worked out again when the blocks or the editor change.
	const tourContext = useMemo<TourContext | null>(
		() =>
			tourStep === null
				? null
				: {
						project: currentProject(),
						view,
						wiringShown,
						live,
						simulated: isSimPort(port),
						pressed: JSON.parse(pressedPins) as string[],
						userCode,
						checks,
					},
		// tourEdits is not read: it changes when the blocks change, so that currentProject() runs again.
		// eslint-disable-next-line react-hooks/exhaustive-deps
		[tourStep, tourEdits, view, wiringShown, live, port, pressedPins, userCode, checks, currentProject]
	);

	const boardParts = useMemo(() => simParts(simPlan, simState), [simPlan, simState]);
	/** The virtual board drawn as the wiring diagram, at the bottom of the work area (the host draws it). */
	const boardShown = simulated && !!simPlan?.svg;
	const boardHeight = boardFolded ? "40px" : boardExpanded ? "72%" : "50%";
	/** The column of panels on the right (virtual board, live values, serial monitor...) is shown. */
	const sidePanels =
		(live && liveRows.length > 0) || (simulated && !boardShown) || wiringHints.length > 0 || monitorShown || tutorialPage !== null;

	return (
		<HoverNames t={t}>
			<AppShell header={{ height: 64 }} padding={0}>
				<AppShell.Header px="md">
					<Group h="100%" gap="sm" wrap="nowrap" role="toolbar" aria-label={t("toolbar.label")}>
						{/* The name of the tool is in the window title: the logo is enough here. */}
						<img src={logo} alt={t("app.title")} width={36} height={36} style={{ borderRadius: 6, flexShrink: 0 }} />
						<TextInput
							aria-label={t("project.name")}
							value={name}
							onChange={(event) => {
								setName(event.currentTarget.value);
								markDirty();
							}}
							miw={80}
							maw={200}
							style={{ flex: 1, minWidth: 80 }}
						/>
						<ActionIcon.Group style={{ flexShrink: 0 }}>
							<Tooltip label={t("toolbar.new")}>
								<ActionIcon variant="default" size="lg" aria-label={t("toolbar.new")} onClick={() => setGalleryShown(true)}>
									<IconFilePlus size={18} />
								</ActionIcon>
							</Tooltip>
							<Tooltip label={t("toolbar.open")}>
								<ActionIcon variant="default" size="lg" aria-label={t("toolbar.open")} onClick={() => void projectIO.open()}>
									<IconFolderOpen size={18} />
								</ActionIcon>
							</Tooltip>
							<Menu position="bottom-start" onOpen={() => void projectIO.loadRecent()} withinPortal>
								<Tooltip label={t("toolbar.recent")}>
									<Menu.Target>
										<ActionIcon variant="default" size="lg" aria-label={t("toolbar.recent")}>
											<IconHistory size={18} />
										</ActionIcon>
									</Menu.Target>
								</Tooltip>
								<Menu.Dropdown maw={420}>
									<Menu.Label>{t("toolbar.recent")}</Menu.Label>
									{projectIO.recent.length === 0 && <Menu.Item disabled>{t("recent.none")}</Menu.Item>}
									{projectIO.recent.map((entry) => (
										<Menu.Item
											key={entry.path}
											onClick={() => void projectIO.openRecent(entry.path)}
											leftSection={
												entry.thumbnail ? (
													<img src={entry.thumbnail} alt="" width={64} height={40} style={{ objectFit: "contain" }} />
												) : (
													<IconFile size={20} />
												)
											}
										>
											<Text size="sm" fw={600} truncate>
												{entry.name}
											</Text>
											<Text size="xs" c="dimmed" truncate>
												{entry.path}
											</Text>
										</Menu.Item>
									))}
								</Menu.Dropdown>
							</Menu>
							<Tooltip label={`${t("toolbar.save")} (${shortcut("S")})`}>
								<ActionIcon variant="default" size="lg" aria-label={t("toolbar.save")} onClick={() => void projectIO.save()}>
									<IconDeviceFloppy size={18} />
								</ActionIcon>
							</Tooltip>
						</ActionIcon.Group>
						<SegmentedControl
							aria-label={t("view.label")}
							data={[
								{ value: "blocks", label: t("view.blocks"), disabled: program !== "blocks" || live },
								{ value: "code", label: t("view.code"), disabled: live },
							]}
							value={view}
							onChange={(value) => void (value === "code" ? showCodeView() : showBlocksView())}
						/>
						<Select
							aria-label={t("board.label")}
							data={boards.map((board) => ({
								value: board.id,
								label: needsPackage(boardPackages, board.id) ? `${board.name} ${t("board.to_install")}` : board.name,
							}))}
							value={boardId}
							onChange={(value) => {
								if (value) {
									setBoardId(value);
									markDirty();
								}
							}}
							allowDeselect={false}
							disabled={live || liveMode.starting}
							miw={100}
							maw={190}
							style={{ flex: 1, minWidth: 100 }}
						/>
						<Select
							aria-label={t("port.label")}
							placeholder={t("port.none")}
							data={[
								...ports,
								...wifiPorts(boardId, wifiAddresses, {
									accessPoint: t("port.wifi_access_point"),
									home: t("port.wifi_home", { address: "{address}" }),
								}),
								...bluetoothPorts(boardId, bluetoothBoards, t("port.bluetooth", { name: "{name}" })),
								{ address: SIM_PORT, label: t("port.simulation") },
							].map((candidate) => ({ value: candidate.address, label: candidate.label }))}
							value={port}
							onChange={setPort}
							disabled={live || liveMode.starting}
							miw={100}
							maw={240}
							style={{ flex: 1, minWidth: 100 }}
						/>
						<Tooltip label={t("port.refresh")}>
							<ActionIcon variant="default" size="lg" aria-label={t("port.refresh")} onClick={() => void refreshPorts(true)}>
								<IconRefresh size={18} />
							</ActionIcon>
						</Tooltip>
						<Group gap="xs" ml="auto" wrap="nowrap" style={{ flexShrink: 0 }}>
							<Tooltip label={t("toolbar.tutorials")}>
								<ActionIcon
									variant={tutorialPage !== null ? "filled" : "default"}
									size="lg"
									aria-label={t("toolbar.tutorials")}
									aria-pressed={tutorialPage !== null}
									onClick={() => setTutorialPage((page) => (page === null ? docsHome : null))}
								>
									<IconSchool size={18} />
								</ActionIcon>
							</Tooltip>
							<Tooltip label={t("libraries.title")}>
								<ActionIcon variant="default" size="lg" aria-label={t("libraries.title")} onClick={() => setLibrariesShown(true)}>
									<IconBooks size={18} />
								</ActionIcon>
							</Tooltip>
							<Tooltip label={t("monitor.toggle")}>
								<ActionIcon
									variant={monitorShown ? "filled" : "default"}
									size="lg"
									aria-label={t("monitor.toggle")}
									aria-pressed={monitorShown}
									onClick={() => setMonitorShown((shown) => !shown)}
								>
									<IconTerminal2 size={18} />
								</ActionIcon>
							</Tooltip>
							{hasWifi(boardId) && (
								<Tooltip label={t("wifi.title")}>
									<ActionIcon variant="default" size="lg" aria-label={t("wifi.title")} onClick={() => setWifiShown(true)}>
										<IconWifi size={18} />
									</ActionIcon>
								</Tooltip>
							)}
							{reachableByBluetooth(boardId) && (
								<Tooltip label={t("bluetooth.title")}>
									<ActionIcon
										variant="default"
										size="lg"
										aria-label={t("bluetooth.title")}
										onClick={() => setBluetoothShown(true)}
									>
										<IconBluetooth size={18} />
									</ActionIcon>
								</Tooltip>
							)}
							{/* The wiring diagram in both views: it is computed from the blocks, kept in the code view too. */}
							<Tooltip label={t("toolbar.wiring")}>
								<ActionIcon variant="default" size="lg" aria-label={t("toolbar.wiring")} onClick={() => setWiringShown(true)}>
									<IconPlugConnected size={18} />
								</ActionIcon>
							</Tooltip>
							{/* The code of the blocks: the Blocks / Code switch (no button of its own any more). */}
							{view === "code" && (
								<Tooltip label={t("program.help")}>
									<ActionIcon variant="default" size="lg" aria-label={t("program.help")} onClick={() => setHelpShown(true)}>
										<IconHelp size={18} />
									</ActionIcon>
								</Tooltip>
							)}
							{/* On a narrow window these three buttons keep only their icon (the name in a tooltip). */}
							<Tooltip label={t(live ? "toolbar.stop_live" : "toolbar.live")} disabled={!compact}>
								<Button
									color={live ? "pink" : "blue"}
									variant={live ? "filled" : "light"}
									leftSection={compact ? undefined : live ? <IconPlayerStop size={18} /> : <IconPlayerPlay size={18} />}
									aria-label={t(live ? "toolbar.stop_live" : "toolbar.live")}
									px={compact ? "xs" : undefined}
									disabled={program === "cpp"}
									loading={liveMode.starting}
									onClick={() => void toggleLive()}
								>
									{compact ? (
										live ? <IconPlayerStop size={18} /> : <IconPlayerPlay size={18} />
									) : (
										t(live ? "toolbar.stop_live" : "toolbar.live")
									)}
								</Button>
							</Tooltip>
							{canStep && (
								<ActionIcon.Group>
									<Tooltip label={`${t(livePaused ? "live.resume" : "live.pause")} (F9)`}>
										<ActionIcon
											variant={livePaused ? "filled" : "default"}
											color="pink"
											size="lg"
											aria-label={t(livePaused ? "live.resume" : "live.pause")}
											aria-pressed={livePaused}
											onClick={toggleLivePause}
										>
											{livePaused ? <IconPlayerPlay size={18} /> : <IconPlayerPause size={18} />}
										</ActionIcon>
									</Tooltip>
									<Tooltip label={`${t("live.next_block")} (F10)`}>
										<ActionIcon
											variant="default"
											size="lg"
											aria-label={t("live.next_block")}
											disabled={!livePaused}
											onClick={liveStep}
										>
											<IconPlayerTrackNext size={18} />
										</ActionIcon>
									</Tooltip>
								</ActionIcon.Group>
							)}
							<Tooltip label={t("toolbar.build")} disabled={!compact}>
								<Button
									color="green"
									leftSection={compact ? undefined : <IconCheck size={18} />}
									aria-label={t("toolbar.build")}
									px={compact ? "xs" : undefined}
									loading={busy}
									disabled={live || liveMode.starting}
									onClick={() => void run("build")}
								>
									{compact ? <IconCheck size={18} /> : t("toolbar.build")}
								</Button>
							</Tooltip>
							<Tooltip label={t("toolbar.upload")} disabled={!compact}>
								<Button
									color="orange"
									leftSection={compact ? undefined : <IconUpload size={18} />}
									aria-label={t("toolbar.upload")}
									px={compact ? "xs" : undefined}
									loading={busy}
									disabled={live || liveMode.starting || isScript(program)}
									onClick={() => void run("upload")}
								>
									{compact ? <IconUpload size={18} /> : t("toolbar.upload")}
								</Button>
							</Tooltip>
							<Tooltip label={t("settings.title")}>
								<ActionIcon variant="default" size="lg" aria-label={t("settings.title")} onClick={() => setSettingsShown(true)}>
									<IconSettings size={18} />
								</ActionIcon>
							</Tooltip>
						</Group>
					</Group>
				</AppShell.Header>

				<AppShell.Main style={{ position: "relative", height: "100dvh" }}>
					<LoadingOverlay
						visible={loading !== null}
						zIndex={300}
						overlayProps={{ blur: 1 }}
						loaderProps={{
							children: (
								<Stack align="center" gap="sm">
									<Loader />
									<Text fw={600}>{loading}</Text>
								</Stack>
							),
						}}
					/>
					<div style={{ position: "absolute", inset: `64px 0 ${boardShown ? boardHeight : "0"} 0` }}>
						{view === "code" ? (
							<CodeView
								t={t}
								language={language}
								editorKey={editorKey}
								tab={codeTab}
								onTab={setCodeTab}
								program={program}
								onProgram={(next) => void switchProgram(next)}
								programCode={codeRef.current}
								onProgramCode={(typed) => {
									codeRef.current = typed;
									codeEdited.current = true;
									markDirty();
								}}
								programProblems={programProblems}
								generated={blocksCode}
								// The ref, not the state: it holds what was typed since (the editor remounts on each tab or view switch).
								userCode={userCodeRef.current}
								onUserCode={(typed) => {
									if (userCodeRef.current) userCodeRef.current = { ...userCodeRef.current, code: typed };
									markDirty();
								}}
								onUserLanguage={changeUserLanguage}
								userProblems={userProblems}
								disabled={live}
							/>
						) : (
							<Editor
								key={editorKey}
								ref={editor}
								language={language}
								board={findBoard(boardId)}
								initialState={initialState.current}
								library={library}
								onSaveGroup={(blocks, groupName) => void saveGroup(blocks, groupName)}
								onManageLibrary={() => setLibraryShown(true)}
								userDeclarations={declarations}
								onOpenCode={() => void showCodeView("mine")}
								lockedBlocks={lockedBlocks}
								onError={fail}
								onLoadError={(lost) =>
									setStatus({ kind: "error", message: t("status.load_failed", { count: String(lost) }) })
								}
								onChange={() => {
									markDirty();
									if (tourStep !== null) setTourEdits((count) => count + 1);
									if (!live) return;
									// Live mode: send the new blocks once the child stops dragging for a moment.
									liveMode.scheduleUpdate(() => {
										if (isSimPort(port)) refreshSimPlan();
									});
								}}
							/>
						)}
					</div>
					{boardShown && simPlan?.svg && (
						<div className="s2a-board-panel" style={{ height: boardHeight }}>
							{boardFolded && (
								<Group className="s2a-board-folded" justify="space-between" wrap="nowrap">
									<Text fw={700} size="sm">
										{t("sim.title")}
									</Text>
									<FoldButton folded onToggle={() => setBoardFolded(false)} t={t} />
								</Group>
							)}
							<div className="s2a-board-controls" style={{ display: boardFolded ? "none" : undefined }}>
								<Simulator
									controlsOnly
									plan={simPlan}
									state={simState}
									phone={simPhone}
									t={t}
									maxHeight="none"
									onInput={(...input) => void bridge.simInput(...input).catch(fail)}
								/>
							</div>
							<div className="s2a-board-drawing" style={{ display: boardFolded ? "none" : undefined }}>
								<Group className="s2a-board-size" gap={4} wrap="nowrap">
									<Tooltip label={t(boardExpanded ? "sim.shrink" : "sim.enlarge")}>
										<ActionIcon
											variant="default"
											aria-label={t(boardExpanded ? "sim.shrink" : "sim.enlarge")}
											onClick={() => setBoardExpanded(!boardExpanded)}
										>
											{boardExpanded ? <IconArrowsMinimize size={16} /> : <IconArrowsMaximize size={16} />}
										</ActionIcon>
									</Tooltip>
									<FoldButton folded={false} onToggle={() => setBoardFolded(true)} t={t} />
								</Group>
								<SimBoard
									svg={simPlan.svg}
									parts={boardParts}
									state={simState}
									label={t("sim.title")}
									onInput={simInput}
								/>
							</div>
						</div>
					)}
				</AppShell.Main>

				{sidePanels && (
					// One column on the right: never taller than the window, it scrolls when the panels need more.
					<Stack
						gap="sm"
						style={{ position: "fixed", top: 80, right: 24, zIndex: 150, maxHeight: "calc(100dvh - 96px)", overflowY: "auto", paddingBottom: 4 }}
					>
						{simulated && !boardShown && (
							<Simulator
								maxHeight={(live && liveRows.length > 0) || monitorShown || wiringHints.length > 0 ? "28dvh" : "calc(60dvh - 90px)"}
								plan={simPlan}
								state={simState}
								phone={simPhone}
								t={t}
								onInput={(...input) => void bridge.simInput(...input).catch(fail)}
							/>
						)}
						{tutorialPage !== null && (
							<Tutorials
								language={language}
								t={t}
								page={tutorialPage}
								height={simulated ? "30dvh" : (live && liveRows.length > 0) || monitorShown ? "45dvh" : "calc(100dvh - 104px)"}
								onNavigate={(page, pageLanguage) => {
									if (pageLanguage !== language) switchLanguage(pageLanguage);
									setTutorialPage(page);
								}}
								onOpenExample={(exampleId) => {
									const chosen = examples.find((candidate) => candidate.group === exampleId);
									if (chosen) openExample(chosen);
								}}
								onClose={() => setTutorialPage(null)}
								onStartTour={startTour}
							/>
						)}
						{wiringHints.length > 0 && (
							<LiveWiring
								hints={wiringHints}
								t={t}
								onShowBlocks={(blockIds) => {
									if (view !== "blocks") void showBlocksView();
									editor.current?.highlight(blockIds);
								}}
								onClose={() => setWiringClosed(true)}
							/>
						)}
						{live && liveRows.length > 0 && (
							<Card withBorder shadow="sm" w={360}>
								<Group justify="space-between" wrap="nowrap" mb={valuesFolded ? 0 : 4}>
									<Text fw={700} size="sm">
										{t("live.title")}
									</Text>
									<FoldButton folded={valuesFolded} onToggle={() => setValuesFolded(!valuesFolded)} t={t} />
								</Group>
								{!valuesFolded && liveRows.map((row) => (
									<Group key={row.key} justify="space-between" gap="sm" wrap="nowrap">
										<Text size="sm" truncate style={{ flex: 1 }}>
											{row.label}
										</Text>
										<Sparkline values={liveMode.history(row.key)} label={row.label} />
										<Code style={{ minWidth: 56, textAlign: "right" }}>
											{Number.isInteger(row.value) ? row.value : row.value.toFixed(2)}
										</Code>
									</Group>
								))}
							</Card>
						)}
						{monitorShown && (
							<SerialMonitor
								t={t}
								language={language}
								port={port}
								live={live}
								liveLines={liveSnapshot?.output ?? []}
								busy={busy}
								onError={(message, details) => setStatus({ kind: "error", message, details })}
								onClose={() => setMonitorShown(false)}
							/>
						)}
					</Stack>
				)}

				{status && (
					<StatusBanner
						status={status}
						busy={busy}
						t={t}
						space={{
							left: view === "blocks" ? 330 : 64,
							// Beside the panels on the right, not over them: the tutorials are 440 px wide (+ 24 margin),
							// the others (live values, virtual board...) 360 px at most.
							right: tutorialPage !== null ? 480 : sidePanels ? 400 : 110,
							// Above the virtual board's panel when it is open.
							bottom: boardShown ? `calc(${boardHeight} + 16px)` : "16px",
						}}
						onClose={() => setStatus(null)}
						onShowBlock={view === "blocks" ? (blockId) => editor.current?.focusBlock(blockId) : undefined}
					/>
				)}

				{tourStep !== null && tourContext && (
					<Tour
						language={language}
						context={tourContext}
						step={tourStep}
						onStep={changeTourStep}
						onAction={tourAction}
						locked={lockedBlocks.length > 0}
						onClose={() => {
							setTourLocks([]);
							setTourStep(null);
						}}
					/>
				)}
				<Settings
					opened={settingsShown}
					language={language}
					t={t}
					version={version}
					board={boards.find((candidate) => candidate.id === boardId)?.name ?? boardId}
					settings={settings}
					boardPackages={boardPackages}
					onBoardPackagesChanged={() => refreshBoardPackages()}
					hasHost={hasHost()}
					onLanguage={(next) => {
						switchLanguage(next);
						changeSettings({ ...settings, language: next });
					}}
					onSettings={changeSettings}
					update={update}
					onUpdate={updater.setUpdate}
					installing={updater.installing}
					installError={updater.installError}
					onInstall={(release) => void updater.startUpdate(release, readyToClose, forgetDiscard)}
					onClose={() => setSettingsShown(false)}
					onError={fail}
				/>
				<BoardPackageDialog
					language={language}
					t={t}
					boardId={packageAsked}
					packages={boardPackages}
					onInstalled={async () => {
						await refreshBoardPackages();
						setPackageAsked(null);
						const then = afterPackage.current;
						afterPackage.current = null;
						then?.();
					}}
					onClose={() => {
						afterPackage.current = null;
						setPackageAsked(null);
					}}
				/>
				<UnsavedChanges opened={projectIO.unsavedAsked} t={t} onChoice={projectIO.answerUnsaved} />
				<Modal opened={firmwareAsk !== null} onClose={() => setFirmwareAsk(null)} title={t("live.firmware_title")} centered>
					<Text size="sm" mb="md">
						{firmwareAsk}
					</Text>
					<Group justify="flex-end" gap="xs">
						<Button variant="default" onClick={() => setFirmwareAsk(null)}>
							{t("dialog.cancel")}
						</Button>
						<Button
							onClick={() => {
								setFirmwareAsk(null);
								void toggleLive(true);
							}}
						>
							{t("live.firmware_send")}
						</Button>
					</Group>
				</Modal>
				<Modal opened={passwordAsk !== null} onClose={() => setPasswordAsk(null)} title={t("live.password_title")} centered>
					<Text size="sm" mb="md">
						{passwordAsk}
					</Text>
					<Group justify="flex-end" gap="xs">
						<Button variant="default" onClick={() => setPasswordAsk(null)}>
							{t("dialog.cancel")}
						</Button>
						<Button
							onClick={() => {
								setPasswordAsk(null);
								void toggleLive(false, true);
							}}
						>
							{t("live.password_change")}
						</Button>
					</Group>
				</Modal>
				{rosetta && (
					<Card
						withBorder
						shadow="md"
						padding="sm"
						w={460}
						style={{
							position: "fixed",
							top: update && !updater.later ? 236 : 76,
							left: "50%",
							transform: "translateX(-50%)",
							zIndex: 200,
						}}
					>
						<Text size="sm" fw={600}>
							{t("rosetta.title")}
						</Text>
						<Text size="xs" c="dimmed" mt={4}>
							{rosetta}
						</Text>
						<Group gap="xs" mt="sm" justify="flex-end">
							<Button size="xs" variant="subtle" color="gray" onClick={() => setRosetta(null)}>
								{t("update.later")}
							</Button>
							<Button size="xs" loading={installingRosetta} onClick={() => void installRosetta()}>
								{t("rosetta.install")}
							</Button>
						</Group>
					</Card>
				)}
				{libraryNotice && (
					<Card
						withBorder
						shadow="md"
						padding="sm"
						w={460}
						role="status"
						aria-labelledby={LIBRARY_NOTICE_TITLE}
						style={{
							position: "fixed",
							// Below the update and Rosetta cards when they are shown.
							top: 76 + (update && !updater.later ? 160 : 0) + (rosetta ? 160 : 0),
							left: "50%",
							transform: "translateX(-50%)",
							zIndex: 200,
						}}
					>
						<Text id={LIBRARY_NOTICE_TITLE} size="sm" fw={600}>
							{t("library.title")}
						</Text>
						<Text size="xs" c="dimmed" mt={4}>
							{libraryNotice}
						</Text>
						<Group gap="xs" mt="sm" justify="flex-end">
							<Button size="xs" variant="subtle" color="gray" onClick={() => setLibraryNotice(null)}>
								{t("status.close")}
							</Button>
						</Group>
					</Card>
				)}
				{update && !updater.later && (
					<Card
						withBorder
						shadow="md"
						padding="sm"
						w={460}
						style={{ position: "fixed", top: 76, left: "50%", transform: "translateX(-50%)", zIndex: 200 }}
					>
						<Text size="sm" fw={600}>
							{t("update.available", { version: update.version, current: version })}
						</Text>
						<Text size="xs" c="dimmed" mt={4}>
							{t(
								update.download.endsWith(".exe")
									? "update.help"
									: update.download.endsWith(".dmg")
										? "update.help_dmg"
										: "update.help_page"
							)}
						</Text>
						<Group gap="xs" mt="sm" justify="flex-end">
							<Button size="xs" variant="subtle" color="gray" onClick={() => updater.setLater(true)}>
								{t("update.later")}
							</Button>
							<Button size="xs" variant="light" onClick={() => void bridge.openPage(update.page, t("status.browser_failed")).catch(fail)}>
								{t("update.notes")}
							</Button>
							<Button size="xs" loading={updater.installing} onClick={() => void updater.startUpdate(update, readyToClose, forgetDiscard)}>
								{t(update.download.endsWith(".exe") ? "settings.install_update" : "update.download")}
							</Button>
						</Group>
						{updater.installing && (
							<Text size="xs" mt="xs">
								{t("settings.downloading")}
							</Text>
						)}
						{updater.installError && (
							<Text size="xs" c="red" mt="xs">
								{updater.installError}
							</Text>
						)}
					</Card>
				)}
				<Gallery
					opened={galleryShown}
					language={language}
					t={t}
					onBlank={newProject}
					onExample={openExample}
					onTutorial={(group) => {
						const tutorial = tutorialFor(group);
						if (!tutorial) return;
						setGalleryShown(false);
						setTutorialPage(tutorial.path);
					}}
					onClose={() => setGalleryShown(false)}
				/>
				<Modal opened={projectIO.restore !== null} onClose={projectIO.discardRestore} title={t("restore.title")} centered>
					<Text mb="md">
						{projectIO.restore &&
							t("restore.message", {
								name: projectIO.restore.project.name,
								time: new Date(projectIO.restore.savedAt * 1000).toLocaleString(language),
							})}
					</Text>
					<Group justify="flex-end">
						<Button variant="default" onClick={projectIO.discardRestore}>
							{t("restore.discard")}
						</Button>
						<Button onClick={projectIO.acceptRestore} data-autofocus>
							{t("restore.accept")}
						</Button>
					</Group>
				</Modal>
				<WifiDialog
					opened={wifiShown}
					language={language}
					boardId={boardId}
					usbPort={port && !isWifiPort(port) && !isBluetoothPort(port) && !isSimPort(port) ? port : (ports.find((candidate) => !candidate.bluetooth)?.address ?? null)}
					t={t}
					onJoined={(address) => {
						setWifiAddresses(rememberAddress(address));
						setPort(wifiPort(address));
					}}
					onClose={() => setWifiShown(false)}
				/>
				<BluetoothDialog
					opened={bluetoothShown}
					language={language}
					boardId={boardId}
					usbPort={port && !isWifiPort(port) && !isBluetoothPort(port) && !isSimPort(port) ? port : (ports.find((candidate) => !candidate.bluetooth)?.address ?? null)}
					t={t}
					onChosen={(board) => {
						setBluetoothBoards(rememberBoard(board));
						setPort(bluetoothPort(board.address));
					}}
					onClose={() => setBluetoothShown(false)}
				/>
				<ArduinoLibraries
					opened={librariesShown}
					language={language}
					t={t}
					libraries={projectLibraries}
					usesCpp={program === "cpp" || userCode?.language === "cpp"}
					onChange={(update) => {
						setProjectLibraries(update);
						markDirty();
					}}
					onClose={() => setLibrariesShown(false)}
					onError={fail}
				/>
				<Library
					opened={libraryShown}
					groups={library}
					t={t}
					onInsert={(group) => {
						editor.current?.insert(group.blocks);
						setLibraryShown(false);
					}}
					onRename={(group, groupName) => void renameGroup(group, groupName)}
					onRemove={(group) => void removeGroup(group)}
					onExport={() => void exportLibrary()}
					onImport={() => void importLibrary()}
					onClose={() => setLibraryShown(false)}
				/>
				<ProjectWiring
					opened={wiringShown}
					example={example}
					language={language}
					project={currentProject}
					t={t}
					onShowBlocks={(blockIds) => {
						setWiringShown(false);
						// From the code view, back to the blocks first (they are built again).
						void (view === "blocks" ? Promise.resolve() : showBlocksView()).then(() => editor.current?.highlight(blockIds));
					}}
					onClose={() => setWiringShown(false)}
				/>

				<Modal
					opened={helpShown}
					onClose={() => setHelpShown(false)}
					title={`${t("program.help")} - ${programName(helpLanguage, t("program.blocks"))}`}
					size="lg"
				>
					{helpLanguage === "cpp" ? (
						<Text size="sm">{t("program.help_cpp")}</Text>
					) : (
						<Stack gap="sm">
							<Text size="sm">{t("program.help_script")}</Text>
							<Code block>{t("program.help_functions")}</Code>
							<Text size="sm">{t("program.help_loop")}</Text>
						</Stack>
					)}
				</Modal>
			</AppShell>
		</HoverNames>
	);
}
