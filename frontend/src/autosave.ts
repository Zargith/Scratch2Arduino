/** Failed autosaves in a row before the user is told (once). */
export const autosaveWarnAfter = 3;

/**
 * Which edits the host holds in its autosaved copy. An edit count counts as saved only once the
 * host has confirmed it: a failed autosave is retried at the next tick (audit #170). Edit counts
 * only grow, so a slow autosave that ends after a save never moves back to older edits.
 */
export class AutosaveTracker {
	private held = 0;
	private inFlight: number | null = null;
	private failuresInARow = 0;
	private manualSaves = 0;

	/** Whether the project at `edits` needs a new copy. Not while a manual save runs (audit #422). */
	needs(edits: number): boolean {
		return this.manualSaves === 0 && edits !== this.held && edits !== this.inFlight;
	}

	/**
	 * A manual save starts. An autosave of edits made meanwhile could land before the host saves and
	 * drops its copy, leaving those edits with no copy and no retry: autosaves wait until the save
	 * ends, then the edits made during it are copied at the next tick.
	 */
	beginSave(): void {
		this.manualSaves += 1;
	}

	/** The manual save ended (saved, cancelled or failed). */
	endSave(): void {
		this.manualSaves = Math.max(0, this.manualSaves - 1);
	}

	started(edits: number): void {
		this.inFlight = edits;
	}

	succeeded(edits: number): void {
		if (this.inFlight === edits) this.inFlight = null;
		this.held = Math.max(this.held, edits);
		this.failuresInARow = 0;
	}

	/** Records a failure; true the one time the user should be warned. */
	failed(edits: number): boolean {
		if (this.inFlight === edits) this.inFlight = null;
		if (edits <= this.held) return false; // saved meanwhile: nothing was lost
		this.failuresInARow += 1;
		return this.failuresInARow === autosaveWarnAfter;
	}

	/** A copy announced with started() did not happen and failed nothing (a cancelled save). */
	released(edits: number): void {
		if (this.inFlight === edits) this.inFlight = null;
	}

	/** The project was saved or replaced: its edits up to `edits` need no copy. */
	forget(edits: number): void {
		this.held = Math.max(this.held, edits);
	}
}
