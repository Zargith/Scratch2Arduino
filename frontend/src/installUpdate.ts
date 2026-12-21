// Windows update: the program downloads the installer, starts it and closes. When that fails
// (proxy, antivirus, network that blocks the certificate checks), the browser downloads the
// installer instead: it gets through where the program cannot.
import { bridge } from "@/bridge";
import type { Language } from "@/catalog";
import { describeError } from "@/describeError";
import type { MessageKey } from "@/i18n";
import type { Release } from "@/updates";

/**
 * "" when the installer started (`afterStarted` then closes the program), else the message to show.
 * A refused administrator prompt is the user's choice: said, not an error, no browser download.
 */
export async function installRelease(
	release: Release,
	language: Language,
	t: (key: MessageKey) => string,
	afterStarted: () => Promise<string> = async () => ""
): Promise<string> {
	let started: boolean | "cancelled";
	try {
		started = await bridge.installUpdate(release.download, language);
	} catch (error) {
		if (await bridge.openUrl(release.download).catch(() => false)) return t("update.failed_browser");
		return describeError(error, t);
	}
	if (started === "cancelled") return t("update.cancelled");
	// Closing the program is not part of the download: a failure there must not start another download.
	if (started) return afterStarted().catch((error: unknown) => describeError(error, t));
	// Not "the installer started" when the browser did not open either (audit #304).
	try {
		return (await bridge.openUrl(release.download)) ? "" : t("status.browser_failed");
	} catch (error) {
		return describeError(error, t);
	}
}
