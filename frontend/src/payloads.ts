// Runtime checks of what the C++ host answers, for the answers that carry a project or the Live
// state (audit #177). TypeScript only trusts the declared types; a host bug, an older host or a
// damaged file could still hand the page something else, which would then break the editor far
// from the cause. A bad answer becomes a HostAnswerError, shown as a message like a failed call.
import type { AutosavedProject, LiveSnapshot, OpenAnswer, Port, SimState, WiringPlan } from "@/bridge";
import type { SavedGroup } from "@/myBlocks";
import { isProject, type Project } from "@/project/convert";

/** The host answered something that does not have the expected shape. */
export class HostAnswerError extends Error {
	constructor(
		/** The host function that answered ("emb_open"). */
		readonly fn: string
	) {
		super(`unexpected answer from ${fn}`);
		this.name = "HostAnswerError";
	}
}

type Fields = Record<string, unknown>;

const isObject = (value: unknown): value is Fields => typeof value === "object" && value !== null && !Array.isArray(value);
const isString = (value: unknown): value is string => typeof value === "string";
const isNumber = (value: unknown): value is number => typeof value === "number" && Number.isFinite(value);
const isStringList = (value: unknown): value is string[] => Array.isArray(value) && value.every(isString);
/** Values of a variable or a reading: the host writes NaN and Infinity (a doubled variable that overflowed) as null. */
const isNumberMap = (value: unknown): value is Record<string, number | null> =>
	isObject(value) && Object.values(value).every((entry) => entry === null || isNumber(entry));
/** The numbers of a map, without the null ones (no value to show or to draw). */
const numbersOnly = (map: Record<string, number | null>): Record<string, number> =>
	Object.fromEntries(Object.entries(map).filter((entry): entry is [string, number] => entry[1] !== null));
/** A field left out, or of the expected type. */
const optional = (value: unknown, check: (value: unknown) => boolean) => value === undefined || check(value);

/**
 * emb_open, emb_open_recent, emb_startup_project, emb_open_anyway: null when cancelled or nothing
 * to open; {newer: true, name} for a project made with a newer version (audit #188).
 */
export function checkOpened(fn: string, answer: unknown): OpenAnswer | null {
	if (answer === null) return null;
	if (isObject(answer) && isString(answer.path) && optional(answer.name, isString) && isProject(answer.project)) {
		// Rebuilt: a stray "newer" key must not make an opened project look like a newer one.
		const opened = { path: answer.path, project: answer.project as unknown as Project };
		return isString(answer.name) ? { ...opened, name: answer.name } : opened;
	}
	if (isObject(answer) && answer.newer === true && isString(answer.name)) {
		return { newer: true, name: answer.name };
	}
	throw new HostAnswerError(fn);
}

/** emb_autosaved: null when no copy is kept. */
export function checkAutosaved(answer: unknown): AutosavedProject | null {
	if (answer === null) return null;
	if (isObject(answer) && isString(answer.path) && isNumber(answer.savedAt) && isProject(answer.project)) {
		return answer as unknown as AutosavedProject;
	}
	throw new HostAnswerError("emb_autosaved");
}

/** emb_library_problem: null when My blocks were read without trouble (#305). */
export function checkLibraryProblem(answer: unknown): { message: string } | null {
	if (answer === null) return null;
	if (isObject(answer) && isString(answer.message)) return { message: answer.message };
	throw new HostAnswerError("emb_library_problem");
}

const liveStates: ReadonlySet<unknown> = new Set<LiveSnapshot["state"]>([
	"connecting",
	"flashing",
	"running",
	"finished",
	"stopped",
	"failed",
	"needs_firmware",
	"needs_password",
]);

const isWiringWarning = (value: unknown) => isObject(value) && isString(value.message) && isStringList(value.blockIds);
const isOutputLine = (value: unknown) => isObject(value) && isString(value.text) && typeof value.error === "boolean";
const listOf = (check: (value: unknown) => boolean) => (value: unknown) => Array.isArray(value) && value.every(check);

/** emb_live_state, polled while the Live mode runs. */
export function checkLiveSnapshot(answer: unknown): LiveSnapshot {
	const valid =
		isObject(answer) &&
		liveStates.has(answer.state) &&
		optional(answer.message, isString) &&
		optional(answer.details, isString) &&
		optional(answer.running, isStringList) &&
		optional(answer.paused, (value) => typeof value === "boolean") &&
		optional(answer.wiring, listOf(isWiringWarning)) &&
		optional(answer.problems, isStringList) &&
		optional(answer.variables, isNumberMap) &&
		optional(answer.readings, isNumberMap) &&
		optional(answer.output, listOf(isOutputLine)) &&
		optional(answer.outputCount, isNumber) &&
		optional(answer.line, isNumber) &&
		optional(answer.file, isString);
	if (!valid) throw new HostAnswerError("emb_live_state");
	const snapshot = answer as unknown as LiveSnapshot;
	const { variables, readings } = answer as { variables?: Record<string, number | null>; readings?: Record<string, number | null> };
	return {
		...snapshot,
		...(variables ? { variables: numbersOnly(variables) } : {}),
		...(readings ? { readings: numbersOnly(readings) } : {}),
	};
}

const isBoolean = (value: unknown): value is boolean => typeof value === "boolean";
const isNumberList = (value: unknown): value is number[] => Array.isArray(value) && value.every(isNumber);
/** An object whose every value passes `check`. */
const mapOf = (check: (value: unknown) => boolean) => (value: unknown) => isObject(value) && Object.values(value).every(check);

/** A "My blocks" group: its blocks are counted and inserted, so their scripts must be lists. */
const isSavedGroup = (value: unknown): value is SavedGroup =>
	isObject(value) &&
	isString(value.id) &&
	isString(value.name) &&
	isProject(value.blocks) &&
	value.blocks.scripts.every((script) => isObject(script) && Array.isArray(script.blocks));

/** emb_library: the saved groups of "My blocks". */
export function checkLibrary(answer: unknown): SavedGroup[] {
	if (Array.isArray(answer) && answer.every(isSavedGroup)) return answer;
	throw new HostAnswerError("emb_library");
}

/** emb_library_add: the group just saved. */
export function checkSavedGroup(answer: unknown): SavedGroup {
	if (isSavedGroup(answer)) return answer;
	throw new HostAnswerError("emb_library_add");
}

/** emb_ports: the boards and ports found. */
export function checkPorts(answer: unknown): Port[] {
	const isPort = (value: unknown) =>
		isObject(value) && isString(value.address) && isString(value.label) && optional(value.boardId, isString) && optional(value.bluetooth, isBoolean);
	if (Array.isArray(answer) && answer.every(isPort)) return answer as Port[];
	throw new HostAnswerError("emb_ports");
}

/** emb_wiring: the components of a project and the drawing. */
export function checkWiring(answer: unknown): WiringPlan {
	const isConnection = (value: unknown) =>
		isObject(value) && isString(value.componentPin) && isString(value.boardPin) && isString(value.via) && optional(value.role, isString);
	const isComponent = (value: unknown) =>
		isObject(value) &&
		isString(value.kind) &&
		isString(value.name) &&
		isString(value.note) &&
		isStringList(value.blockIds) &&
		listOf(isConnection)(value.connections);
	const valid =
		isObject(answer) && listOf(isComponent)(answer.components) && listOf(isWiringWarning)(answer.warnings) && optional(answer.svg, isString);
	if (!valid) throw new HostAnswerError("emb_wiring");
	return answer as unknown as WiringPlan;
}

/** emb_sim_state, polled in the simulation: null before the first start. */
export function checkSimState(answer: unknown): SimState | null {
	if (answer === null) return null;
	const numbers = mapOf(isNumber);
	const strings = mapOf(isString);
	const valid =
		isObject(answer) &&
		mapOf((mode) => mode === "input" || mode === "pullup" || mode === "output")(answer.modes) &&
		mapOf((output) => isObject(output) && isNumber(output.level) && isBoolean(output.pwm))(answer.outputs) &&
		numbers(answer.servos) &&
		optional(answer.steppers, numbers) &&
		optional(answer.digits, strings) &&
		numbers(answer.tones) &&
		isStringList(answer.lcd) &&
		isStringList(answer.lcd16) &&
		isStringList(answer.oled) &&
		mapOf(listOf(isNumberList))(answer.pixels) &&
		mapOf(isNumberList)(answer.matrices) &&
		isStringList(answer.phone) &&
		mapOf(isBoolean)(answer.pressed) &&
		numbers(answer.analog) &&
		numbers(answer.distances) &&
		mapOf(isNumberList)(answer.climates);
	if (!valid) throw new HostAnswerError("emb_sim_state");
	return answer as unknown as SimState;
}
