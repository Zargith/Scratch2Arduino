import { afterEach, describe, expect, it, vi } from "vitest";

import { bridge } from "@/bridge";
import { translate, type MessageKey } from "@/i18n";
import { installRelease } from "@/installUpdate";

const release = {
	version: "9.0.0",
	page: "https://github.com/Zargith/Scratch2Arduino/releases/tag/v9.0.0",
	download: "https://github.com/Zargith/Scratch2Arduino/releases/download/v9.0.0/Scratch2Arduino_installer.exe",
};
const t = (key: MessageKey) => translate("fr", key);

describe("update installation", () => {
	afterEach(() => vi.restoreAllMocks());

	it("lets the program download and start the installer", async () => {
		const install = vi.spyOn(bridge, "installUpdate").mockResolvedValue(true);
		const openUrl = vi.spyOn(bridge, "openUrl").mockResolvedValue(true);
		expect(await installRelease(release, "fr", t)).toBe("");
		expect(install).toHaveBeenCalledWith(release.download, "fr");
		expect(openUrl).not.toHaveBeenCalled();
	});

	it("says a refused administrator prompt, without an error or a browser download (audit #308)", async () => {
		vi.spyOn(bridge, "installUpdate").mockResolvedValue("cancelled");
		const openUrl = vi.spyOn(bridge, "openUrl").mockResolvedValue(true);
		expect(await installRelease(release, "fr", t)).toBe(translate("fr", "update.cancelled"));
		expect(openUrl).not.toHaveBeenCalled();
	});

	it("leaves closing the program to the caller once the installer started", async () => {
		vi.spyOn(bridge, "installUpdate").mockResolvedValue(true);
		const afterStarted = vi.fn(async () => translate("fr", "update.waiting"));
		expect(await installRelease(release, "fr", t, afterStarted)).toBe(translate("fr", "update.waiting"));
		expect(afterStarted).toHaveBeenCalledOnce();
	});

	it("has the browser download the installer when the program cannot", async () => {
		vi.spyOn(bridge, "installUpdate").mockRejectedValue(new Error("Impossible de télécharger"));
		const openUrl = vi.spyOn(bridge, "openUrl").mockResolvedValue(true);
		expect(await installRelease(release, "fr", t)).toBe(t("update.failed_browser"));
		expect(openUrl).toHaveBeenCalledWith(release.download);
	});

	it("does not say the installer started when the browser did not open (audit #304)", async () => {
		vi.spyOn(bridge, "installUpdate").mockResolvedValue(false);
		vi.spyOn(bridge, "openUrl").mockResolvedValue(false);
		expect(await installRelease(release, "fr", t)).toBe(t("status.browser_failed"));
	});

	it("shows the error when the browser cannot be opened either", async () => {
		vi.spyOn(bridge, "installUpdate").mockRejectedValue(new Error("Impossible de télécharger"));
		vi.spyOn(bridge, "openUrl").mockResolvedValue(false);
		expect(await installRelease(release, "fr", t)).toBe("Impossible de télécharger");
	});
});
