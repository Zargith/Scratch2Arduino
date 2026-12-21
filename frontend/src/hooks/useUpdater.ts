import { useCallback, useRef, useState } from "react";

import { bridge } from "@/bridge";
import type { Language } from "@/catalog";
import type { MessageKey } from "@/i18n";
import { installRelease } from "@/installUpdate";
import { findUpdate, platform, type Release } from "@/updates";

interface UpdaterOptions {
	language: Language;
	t: (key: MessageKey) => string;
	/** Shows an error in the status banner. */
	fail: (error: unknown) => void;
}

export interface Updater {
	/** A newer release, offered until the user says "Later" (never forced). */
	update: Release | null;
	setUpdate: (release: Release | null) => void;
	/** "Later" hides the notice; the settings still show the release found (no new check). */
	later: boolean;
	setLater: (later: boolean) => void;
	/** Windows: the installer is being downloaded, or why it failed. */
	installing: boolean;
	installError: string;
	/** Looks for a newer release than `version`, in the background (no network is no problem). */
	check: (version: string) => void;
	/** `readyToClose`: true when the program may close now (asks to save first when the project changed). */
	startUpdate: (release: Release, readyToClose: () => Promise<boolean>, forgetDiscard: () => void) => Promise<void>;
}

/** Only the Windows installer closes the program; elsewhere the link is just opened. */
const installCloses = (download: string) => platform(navigator.userAgent) === "windows" && download.endsWith(".exe");

/** The update offered to the user: found at start-up, installed on Windows, downloaded elsewhere. */
export function useUpdater({ language, t, fail }: UpdaterOptions): Updater {
	const [update, setUpdate] = useState<Release | null>(null);
	const [later, setLater] = useState(false);
	const [installing, setInstalling] = useState(false);
	const [installError, setInstallError] = useState("");
	const updating = useRef(false);

	const check = useCallback((version: string) => {
		void findUpdate(version)
			.then((release) => {
				if (release) setUpdate(release);
			})
			.catch(() => undefined);
	}, []);

	/**
	 * Windows: the program downloads and starts the installer, then closes (the browser downloads it
	 * when that fails). Elsewhere the browser downloads the .dmg (or shows the release page).
	 */
	const startUpdate = async (release: Release, readyToClose: () => Promise<boolean>, forgetDiscard: () => void) => {
		if (!installCloses(release.download)) {
			await bridge.openPage(release.download, t("status.browser_failed")).catch(fail);
			return;
		}
		// A second click while the first is asking or installing does nothing (audit #196).
		if (updating.current) return;
		updating.current = true;
		try {
			if (!(await readyToClose())) return;
			setInstalling(true);
			setInstallError("");
			// Changes made during the download are asked about again: the installer is already waiting.
			const closeWhenSaved = async () => {
				if (!(await readyToClose())) return t("update.waiting");
				await bridge.quit();
				return "";
			};
			setInstallError(await installRelease(release, language, t, closeWhenSaved));
		} finally {
			setInstalling(false);
			updating.current = false;
			forgetDiscard(); // the program did not close: what was discarded is asked about again
		}
	};

	return {
		update,
		setUpdate,
		later,
		setLater,
		installing,
		installError,
		check,
		startUpdate,
	};
}
