// Runtime checks of what the C++ host answers, for the answers that carry a project or the Live
// state (audit #177). TypeScript only trusts the declared types; a host bug, an older host or a
// damaged file could still hand the page something else, which would then break the editor far
// from the cause. A bad answer becomes a HostAnswerError, shown as a message like a failed call.
import type { AutosavedProject, LiveSnapshot, OpenedProject } from "@/bridge";
import { isProject } from "@/project/convert";

/** The host answered something that does not have the expected shape. */
export class HostAnswerError extends Error {
	constructor(
		/** The host function that answered ("s2a_open"). */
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
const isNumberMap = (value: unknown): value is Record<string, number> => isObject(value) && Object.values(value).every(isNumber);
/** A field left out, or of the expected type. */
const optional = (value: unknown, check: (value: unknown) => boolean) => value === undefined || check(value);

/** s2a_open, s2a_open_recent, s2a_startup_project: null when cancelled or nothing to open. */
export function checkOpened(fn: string, answer: unknown): OpenedProject | null {
	if (answer === null) return null;
	if (isObject(answer) && isString(answer.path) && optional(answer.name, isString) && isProject(answer.project)) {
		return answer as unknown as OpenedProject;
	}
	throw new HostAnswerError(fn);
}

/** s2a_autosaved: null when no copy is kept. */
export function checkAutosaved(answer: unknown): AutosavedProject | null {
	if (answer === null) return null;
	if (isObject(answer) && isString(answer.path) && isNumber(answer.savedAt) && isProject(answer.project)) {
		return answer as unknown as AutosavedProject;
	}
	throw new HostAnswerError("s2a_autosaved");
}

const liveStates: ReadonlySet<unknown> = new Set<LiveSnapshot["state"]>([
	"connecting",
	"flashing",
	"running",
	"finished",
	"stopped",
	"failed",
	"needs_firmware",
]);

const isWiringWarning = (value: unknown) => isObject(value) && isString(value.message) && isStringList(value.blockIds);
const isOutputLine = (value: unknown) => isObject(value) && isString(value.text) && typeof value.error === "boolean";
const listOf = (check: (value: unknown) => boolean) => (value: unknown) => Array.isArray(value) && value.every(check);

/** s2a_live_state, polled while the Live mode runs. */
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
	if (!valid) throw new HostAnswerError("s2a_live_state");
	return answer as unknown as LiveSnapshot;
}
