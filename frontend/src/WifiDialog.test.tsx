import { act } from "react";
import { afterEach, describe, expect, it, vi } from "vitest";

import type { HostFunctions, WifiSetup } from "@/bridge";
import { translate, type MessageKey } from "@/i18n";
import { clearHost, installHost, waitUntil } from "@/test/app";
import { button, input, renderUi, typeInto, type Rendered } from "@/test/render";
import { WifiDialog } from "@/WifiDialog";

let rendered: Rendered | null = null;
afterEach(() => {
	rendered?.unmount();
	rendered = null;
	clearHost();
});

const t = (key: MessageKey, params?: Record<string, string>) => translate("fr", key, params);

/** What the host answers (s2a_wifi_setup), with the access point fields it always sends. */
function setup(answer: Pick<WifiSetup, "ok" | "message"> & Partial<WifiSetup>): WifiSetup {
	return { accessPoint: "Scratch2Arduino-1234", accessPointAddress: "192.168.4.1", address: "", ...answer };
}

function show(usbPort: string | null, answer: () => Promise<WifiSetup>) {
	const sent: Parameters<HostFunctions["s2a_wifi_setup"]>[] = [];
	installHost({
		s2a_hello: async () => ({ language: "fr", version: "test" }),
		s2a_wifi_setup: async (...args: Parameters<HostFunctions["s2a_wifi_setup"]>) => {
			sent.push(args);
			return answer();
		},
	});
	const onJoined = vi.fn();
	const dialog = (props: { opened?: boolean; boardId?: string; usbPort?: string | null } = {}) => (
		<WifiDialog
			opened={props.opened ?? true}
			language="fr"
			boardId={props.boardId ?? "esp32"}
			usbPort={props.usbPort === undefined ? usbPort : props.usbPort}
			t={t}
			onJoined={onJoined}
			onClose={vi.fn()}
		/>
	);
	rendered = renderUi(dialog());
	return { sent, onJoined, dialog };
}

/** Asks to send "Maison" and waits for the question about the Live program. */
async function askForFirmware() {
	typeInto(input("Nom du réseau Wi-Fi")!, "Maison");
	act(() => button("Envoyer à la carte")!.click());
	await waitUntil(() => button(t("setup.firmware_send")) !== undefined, "the question");
}

const needsFirmware = () => setup({ ok: false, needsFirmware: true, message: "Il faut le programme du mode Live." });

// Audit #201: the Wi-Fi window had no test.
describe("WifiDialog", () => {
	it("sends the home network over USB and gives the board's address", async () => {
		const { sent, onJoined } = show("COM5", async () => setup({ ok: true, message: "La carte a rejoint Maison.", address: "192.168.1.42" }));
		expect(button("Envoyer à la carte")?.disabled).toBe(true); // no name yet
		typeInto(input("Nom du réseau Wi-Fi")!, "  Maison ");
		typeInto(input("Mot de passe")!, "secret");
		act(() => button("Envoyer à la carte")!.click());
		await waitUntil(() => document.body.textContent!.includes("La carte a rejoint Maison."), "the answer");
		expect(sent).toEqual([["COM5", "Maison", "secret", "esp32", "fr", false]]);
		expect(onJoined).toHaveBeenCalledWith("192.168.1.42");
	});

	it("shows why the board did not join, without an address", async () => {
		const { onJoined } = show("COM5", async () => setup({ ok: false, message: "Mot de passe refusé." }));
		typeInto(input("Nom du réseau Wi-Fi")!, "Maison");
		act(() => button("Envoyer à la carte")!.click());
		await waitUntil(() => document.body.textContent!.includes("Mot de passe refusé."), "the answer");
		expect(onJoined).not.toHaveBeenCalled();
	});

	// Issue #306: the program on the board is never replaced by the Live program without asking.
	it("asks before sending the Live program, then sends the network again", async () => {
		const answers = [
			setup({ ok: false, needsFirmware: true, message: "La carte ESP32 ne fait pas encore tourner le programme du mode Live." }),
			setup({ ok: true, message: "La carte a rejoint Maison.", address: "192.168.1.42" }),
		];
		const { sent, onJoined } = show("COM5", async () => answers.shift()!);
		typeInto(input("Nom du réseau Wi-Fi")!, "Maison");
		act(() => button("Envoyer à la carte")!.click());
		await waitUntil(() => button(t("setup.firmware_send")) !== undefined, "the question");
		expect(document.body.textContent).toContain(t("live.firmware_title"));
		expect(document.body.textContent).toContain("ne fait pas encore tourner le programme du mode Live");
		expect(onJoined).not.toHaveBeenCalled();
		act(() => button(t("setup.firmware_send"))!.click());
		await waitUntil(() => document.body.textContent!.includes("La carte a rejoint Maison."), "the answer");
		expect(sent).toEqual([
			["COM5", "Maison", "", "esp32", "fr", false],
			["COM5", "Maison", "", "esp32", "fr", true],
		]);
		expect(onJoined).toHaveBeenCalledWith("192.168.1.42");
	});

	it("sends nothing more when the Live program is refused", async () => {
		const { sent, onJoined } = show("COM5", async () =>
			setup({ ok: false, needsFirmware: true, message: "Il faut le programme du mode Live." })
		);
		typeInto(input("Nom du réseau Wi-Fi")!, "Maison");
		act(() => button("Envoyer à la carte")!.click());
		await waitUntil(() => button(t("setup.firmware_send")) !== undefined, "the question");
		act(() => button(t("dialog.cancel"))!.click());
		expect(button(t("setup.firmware_send"))).toBeUndefined();
		expect(document.body.textContent).not.toContain("Il faut le programme du mode Live.");
		expect(document.body.textContent).toContain(t("setup.nothing_sent"));
		expect(sent).toHaveLength(1);
		expect(onJoined).not.toHaveBeenCalled();
	});

	it("puts the focus on the send button of the question", async () => {
		show("COM5", async () => needsFirmware());
		await askForFirmware();
		expect(document.activeElement).toBe(button(t("setup.firmware_send")));
	});

	it("keeps the network fields still while the question is shown", async () => {
		show("COM5", async () => needsFirmware());
		await askForFirmware();
		expect(input("Nom du réseau Wi-Fi")!.disabled).toBe(true);
		expect(input("Mot de passe")!.disabled).toBe(true);
	});

	it("forgets the question when the window is closed", async () => {
		const { dialog } = show("COM5", async () => needsFirmware());
		await askForFirmware();
		rendered!.update(dialog({ opened: false }));
		rendered!.update(dialog({ opened: true }));
		expect(button(t("setup.firmware_send"))).toBeUndefined();
		expect(document.body.textContent).not.toContain("Il faut le programme du mode Live.");
	});

	it("forgets the question when the board or its port changes", async () => {
		const { dialog, sent } = show("COM5", async () => needsFirmware());
		await askForFirmware();
		rendered!.update(dialog({ usbPort: "COM6" }));
		expect(button(t("setup.firmware_send"))).toBeUndefined();
		await askForFirmware();
		rendered!.update(dialog({ usbPort: "COM6", boardId: "esp8266" }));
		expect(button(t("setup.firmware_send"))).toBeUndefined();
		expect(sent.every((args) => args[5] === false)).toBe(true);
	});

	it("needs the board on USB to send anything", () => {
		show(null, async () => setup({ ok: true, message: "" }));
		typeInto(input("Nom du réseau Wi-Fi")!, "Maison");
		expect(button("Envoyer à la carte")?.disabled).toBe(true);
		expect(document.body.textContent).toContain(t("wifi.no_usb"));
	});
});
