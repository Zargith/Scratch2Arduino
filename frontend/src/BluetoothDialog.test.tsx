import { act } from "react";
import { afterEach, describe, expect, it, vi } from "vitest";

import type { HostFunctions } from "@/bridge";
import { BluetoothDialog } from "@/BluetoothDialog";
import { translate, type MessageKey } from "@/i18n";
import { clearHost, installHost, waitUntil } from "@/test/app";
import { button, renderUi, type Rendered } from "@/test/render";

let rendered: Rendered | null = null;
afterEach(() => {
	rendered?.unmount();
	rendered = null;
	clearHost();
});

const t = (key: MessageKey, params?: Record<string, string>) => translate("fr", key, params);

function show(boardId: string, usbPort: string | null, host: Record<string, (...args: never[]) => Promise<unknown>>) {
	installHost({ s2a_hello: async () => ({ language: "fr", version: "test" }), ...host });
	const onChosen = vi.fn();
	const onClose = vi.fn();
	const dialog = (props: { opened?: boolean; boardId?: string; usbPort?: string | null } = {}) => (
		<BluetoothDialog
			opened={props.opened ?? true}
			language="fr"
			boardId={props.boardId ?? boardId}
			usbPort={props.usbPort === undefined ? usbPort : props.usbPort}
			t={t}
			onChosen={onChosen}
			onClose={onClose}
		/>
	);
	rendered = renderUi(dialog());
	return { onChosen, onClose, dialog };
}

/** A host whose board never runs the Live program, and the calls it got. */
function withoutFirmware() {
	const saved: Parameters<HostFunctions["s2a_bluetooth_module"]>[] = [];
	const host = {
		s2a_bluetooth_module: async (...args: Parameters<HostFunctions["s2a_bluetooth_module"]>) => {
			saved.push(args);
			return { ok: false, needsFirmware: true, message: "Il faut le programme du mode Live." };
		},
	};
	return { saved, host };
}

async function askForFirmware() {
	act(() => button("Enregistrer sur la carte")!.click());
	await waitUntil(() => button(t("setup.firmware_send")) !== undefined, "the question");
}

const robot = { name: "Robot", address: "24:6F:28:AA:BB:CC", port: "bt:24:6F:28:AA:BB:CC" };

// Audit #201: the Bluetooth window had no test.
describe("BluetoothDialog", () => {
	it("finds the boards around and gives the chosen one", async () => {
		const { onChosen, onClose } = show("esp32", null, { s2a_bluetooth_search: async () => ({ ok: true, devices: [robot] }) });
		act(() => button("Chercher les cartes")!.click());
		await waitUntil(() => document.body.textContent!.includes("24:6F:28:AA:BB:CC"), "the board found");
		act(() => button("Choisir")!.click());
		expect(onChosen).toHaveBeenCalledWith(robot);
		expect(onClose).toHaveBeenCalled();
	});

	it("says when no board answers", async () => {
		show("esp32", null, { s2a_bluetooth_search: async () => ({ ok: true, devices: [] }) });
		act(() => button("Chercher les cartes")!.click());
		await waitUntil(() => document.body.textContent!.includes(t("bluetooth.none")), "the empty result");
	});

	it("says why a search failed", async () => {
		show("esp32", null, { s2a_bluetooth_search: async () => ({ ok: false, message: "Le Bluetooth est éteint." }) });
		act(() => button("Chercher les cartes")!.click());
		await waitUntil(() => document.body.textContent!.includes("Le Bluetooth est éteint."), "the failure");
	});

	it("saves the HC-05 pins on an Arduino board over USB", async () => {
		const saved: Parameters<HostFunctions["s2a_bluetooth_module"]>[] = [];
		show("uno", "COM3", {
			s2a_bluetooth_module: async (...args: Parameters<HostFunctions["s2a_bluetooth_module"]>) => {
				saved.push(args);
				return { ok: true, message: "Module enregistré sur la carte." };
			},
		});
		act(() => button("Enregistrer sur la carte")!.click());
		await waitUntil(() => document.body.textContent!.includes("Module enregistré sur la carte."), "the answer");
		expect(saved).toEqual([["COM3", "uno", { rx: "10", tx: "11", baud: 9600 }, "fr", false]]);
	});

	// Issue #306: the program on the board is never replaced by the Live program without asking.
	it("asks before sending the Live program, then saves the module again", async () => {
		const saved: Parameters<HostFunctions["s2a_bluetooth_module"]>[] = [];
		const answers = [
			{ ok: false, needsFirmware: true, message: "La carte Uno ne fait pas encore tourner le programme du mode Live." },
			{ ok: true, message: "Module enregistré sur la carte." },
		];
		show("uno", "COM3", {
			s2a_bluetooth_module: async (...args: Parameters<HostFunctions["s2a_bluetooth_module"]>) => {
				saved.push(args);
				return answers.shift()!;
			},
		});
		act(() => button("Enregistrer sur la carte")!.click());
		await waitUntil(() => button(t("setup.firmware_send")) !== undefined, "the question");
		expect(document.body.textContent).toContain(t("live.firmware_title"));
		act(() => button(t("setup.firmware_send"))!.click());
		await waitUntil(() => document.body.textContent!.includes("Module enregistré sur la carte."), "the answer");
		const module = { rx: "10", tx: "11", baud: 9600 };
		expect(saved).toEqual([
			["COM3", "uno", module, "fr", false],
			["COM3", "uno", module, "fr", true],
		]);
	});

	it("saves nothing when the Live program is refused", async () => {
		const saved: unknown[] = [];
		show("uno", "COM3", {
			s2a_bluetooth_module: async (...args: never[]) => {
				saved.push(args);
				return { ok: false, needsFirmware: true, message: "Il faut le programme du mode Live." };
			},
		});
		act(() => button("Enregistrer sur la carte")!.click());
		await waitUntil(() => button(t("setup.firmware_send")) !== undefined, "the question");
		act(() => button(t("dialog.cancel"))!.click());
		expect(button(t("setup.firmware_send"))).toBeUndefined();
		expect(document.body.textContent).toContain(t("setup.nothing_sent"));
		expect(saved).toHaveLength(1);
	});

	it("puts the focus on the send button of the question", async () => {
		show("uno", "COM3", withoutFirmware().host);
		// The window first puts the focus on its own close button, as when a user opens it.
		await waitUntil(() => document.activeElement !== document.body, "the window's first focus");
		await askForFirmware();
		expect(document.activeElement).toBe(button(t("setup.firmware_send")));
	});

	it("forgets the question when the window is closed", async () => {
		const { dialog } = show("uno", "COM3", withoutFirmware().host);
		await askForFirmware();
		rendered!.update(dialog({ opened: false }));
		rendered!.update(dialog({ opened: true }));
		expect(button(t("setup.firmware_send"))).toBeUndefined();
		expect(document.body.textContent).not.toContain("Il faut le programme du mode Live.");
	});

	it("forgets the question when the board or its port changes", async () => {
		const { saved, host } = withoutFirmware();
		const { dialog } = show("uno", "COM3", host);
		await askForFirmware();
		rendered!.update(dialog({ usbPort: "COM4" }));
		expect(button(t("setup.firmware_send"))).toBeUndefined();
		await askForFirmware();
		rendered!.update(dialog({ usbPort: "COM4", boardId: "nano" }));
		expect(button(t("setup.firmware_send"))).toBeUndefined();
		expect(saved.every((args) => args[4] === false)).toBe(true);
	});

	it("needs the Arduino board on USB to save the module", () => {
		show("uno", null, {});
		expect(button("Enregistrer sur la carte")?.disabled).toBe(true);
		expect(document.body.textContent).toContain(t("bluetooth.module_no_usb"));
	});
});
