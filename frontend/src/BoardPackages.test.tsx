import { MantineProvider } from "@mantine/core";
import { act, type ReactNode } from "react";
import { createRoot, type Root } from "react-dom/client";
import { afterEach, describe, expect, it, vi } from "vitest";

import { BoardPackageDialog, BoardPackageList, formatSize, needsPackage, packageOf } from "@/BoardPackages";
import { bridge, type BoardPackage } from "@/bridge";
import { translate, type MessageKey } from "@/i18n";

const t = (key: MessageKey, params?: Record<string, string>) => translate("fr", key, params);

const avr: BoardPackage = {
	id: "arduino-avr",
	name: "Cartes Arduino AVR",
	boards: ["mega", "nano", "uno"],
	shipped: true,
	version: "",
	installedVersion: "1.8.6",
	downloadBytes: 0,
	diskBytes: 260e6,
};
const esp32: BoardPackage = {
	id: "esp32",
	name: "Cartes ESP32",
	boards: ["esp32"],
	shipped: false,
	version: "3.3.12",
	installedVersion: "",
	downloadBytes: 1.94e9,
	diskBytes: 8e9,
};
const esp8266: BoardPackage = {
	id: "esp8266",
	name: "Cartes ESP8266",
	boards: ["esp8266"],
	shipped: false,
	version: "3.1.2",
	installedVersion: "3.1.2",
	downloadBytes: 0,
	diskBytes: 496e6,
};

let root: Root | null = null;

afterEach(async () => {
	vi.restoreAllMocks();
	if (root) await act(async () => root?.unmount());
	root = null;
	document.body.innerHTML = "";
});

async function render(element: ReactNode) {
	const container = document.createElement("div");
	document.body.append(container);
	root = createRoot(container);
	await act(async () => root?.render(<MantineProvider>{element}</MantineProvider>));
}

const button = (label: string, within: ParentNode = document) =>
	[...within.querySelectorAll("button")].find((item) => item.textContent === label);

describe("board packages", () => {
	it("writes sizes like the core", () => {
		expect(formatSize(1.94e9, "fr")).toBe("1,9 Go");
		expect(formatSize(1.94e9, "en")).toBe("1.9 GB");
		expect(formatSize(8e9, "en")).toBe("8 GB");
		expect(formatSize(12.4e9, "en")).toBe("12 GB");
		expect(formatSize(125e6, "fr")).toBe("125 Mo");
		expect(formatSize(1.5e6, "en")).toBe("1.5 MB");
		expect(formatSize(1200, "fr")).toBe("2 ko");
	});

	it("tells which boards need a package", () => {
		const packages = [avr, esp32, esp8266];
		expect(packageOf(packages, "esp32")?.id).toBe("esp32");
		expect(needsPackage(packages, "esp32")).toBe(true);
		expect(needsPackage(packages, "uno")).toBe(false); // shipped
		expect(needsPackage(packages, "esp8266")).toBe(false); // installed
		expect(needsPackage(null, "esp32")).toBe(false); // list not read yet: never block
	});

	it("lists the packages with their sizes and installs one", async () => {
		const install = vi.spyOn(bridge, "boardPackageInstall").mockResolvedValue({ ok: true, message: "", details: "" });
		const onChanged = vi.fn(async () => undefined);
		await render(<BoardPackageList language="fr" t={t} packages={[avr, esp32, esp8266]} onChanged={onChanged} />);
		const text = document.body.textContent ?? "";
		expect(text).toContain("Fournies avec Scratch2Arduino");
		expect(text).toContain("Environ 1,9 Go à télécharger, 8 Go sur le disque");
		expect(text).toContain("Version 3.1.2, 496 Mo sur le disque");
		// The shipped package has no button.
		expect(document.querySelector('[data-testid="package-arduino-avr"] button')).toBeNull();

		const card = document.querySelector('[data-testid="package-esp32"]') as HTMLElement;
		await act(async () => button("Installer", card)?.click());
		expect(install).toHaveBeenCalledWith("esp32", "fr");
		expect(onChanged).toHaveBeenCalled();
		expect(document.body.textContent).toContain("Cartes ESP32 : installées.");
	});

	it("asks before removing a package", async () => {
		const remove = vi.spyOn(bridge, "boardPackageRemove").mockResolvedValue({ ok: true, message: "", details: "" });
		const confirm = vi.spyOn(window, "confirm").mockReturnValue(false);
		await render(<BoardPackageList language="fr" t={t} packages={[avr, esp32, esp8266]} onChanged={async () => undefined} />);
		const card = document.querySelector('[data-testid="package-esp8266"]') as HTMLElement;
		await act(async () => button("Supprimer", card)?.click());
		expect(confirm).toHaveBeenCalledWith(expect.stringContaining("496 Mo"));
		expect(remove).not.toHaveBeenCalled();

		confirm.mockReturnValue(true);
		await act(async () => button("Supprimer", card)?.click());
		expect(remove).toHaveBeenCalledWith("esp8266", "fr");
	});

	it("shows what a removal left behind", async () => {
		vi.spyOn(bridge, "boardPackageRemove").mockResolvedValue({ ok: true, message: "", details: "removed, but 12 archives stay" });
		vi.spyOn(window, "confirm").mockReturnValue(true);
		await render(<BoardPackageList language="fr" t={t} packages={[avr, esp32, esp8266]} onChanged={async () => undefined} />);
		const card = document.querySelector('[data-testid="package-esp8266"]') as HTMLElement;
		await act(async () => button("Supprimer", card)?.click());
		expect(document.body.textContent).toContain("removed, but 12 archives stay");
	});

	it("offers the package of a chosen board, and goes on once installed", async () => {
		const install = vi.spyOn(bridge, "boardPackageInstall").mockResolvedValue({ ok: true, message: "", details: "" });
		const onInstalled = vi.fn(async () => undefined);
		await render(
			<BoardPackageDialog language="fr" t={t} boardId="esp32" packages={[avr, esp32]} onInstalled={onInstalled} onClose={() => undefined} />
		);
		expect(document.body.textContent).toContain("environ 1,9 Go à télécharger et 8 Go sur le disque");
		await act(async () => button("Installer")?.click());
		expect(install).toHaveBeenCalledWith("esp32", "fr");
		expect(onInstalled).toHaveBeenCalled();
	});

	it("shows why an install failed and keeps the dialog open", async () => {
		vi.spyOn(bridge, "boardPackageInstall").mockResolvedValue({
			ok: false,
			message: "Pas de connexion internet.",
			details: "dial tcp: no such host",
		});
		const onInstalled = vi.fn(async () => undefined);
		const onClose = vi.fn();
		await render(
			<BoardPackageDialog language="fr" t={t} boardId="esp32" packages={[avr, esp32]} onInstalled={onInstalled} onClose={onClose} />
		);
		await act(async () => button("Installer")?.click());
		expect(onInstalled).not.toHaveBeenCalled();
		expect(document.body.textContent).toContain("Pas de connexion internet.");
		await act(async () => button("Plus tard")?.click());
		expect(onClose).toHaveBeenCalled();
	});

	it("cancels an install at any time and says so calmly", async () => {
		let finish: (answer: Awaited<ReturnType<typeof bridge.boardPackageInstall>>) => void = () => undefined;
		vi.spyOn(bridge, "boardPackageInstall").mockReturnValue(new Promise((resolve) => (finish = resolve)));
		const cancel = vi.spyOn(bridge, "boardPackageCancel").mockResolvedValue(undefined);
		const onChanged = vi.fn(async () => undefined);
		await render(<BoardPackageList language="fr" t={t} packages={[avr, esp32, esp8266]} onChanged={onChanged} />);
		const card = document.querySelector('[data-testid="package-esp32"]') as HTMLElement;
		expect(button("Annuler l'installation")).toBeUndefined();
		await act(async () => button("Installer", card)?.click());

		await act(async () => button("Annuler l'installation")?.click());
		expect(cancel).toHaveBeenCalledTimes(1);
		await act(async () => finish({ ok: false, cancelled: true, message: "", details: "" }));
		expect(document.body.textContent).toContain("Cartes ESP32 : installation annulée.");
		expect(document.body.textContent).not.toContain("installées.");
		expect(button("Annuler l'installation")).toBeUndefined();
		expect(onChanged).toHaveBeenCalled();
	});

	it("shows what a slow install has written so far, so it is not taken for a hang (#365)", async () => {
		vi.useFakeTimers({ toFake: ["setTimeout", "clearTimeout"] });
		try {
			let finish: (answer: Awaited<ReturnType<typeof bridge.boardPackageInstall>>) => void = () => undefined;
			vi.spyOn(bridge, "boardPackageInstall").mockReturnValue(new Promise((resolve) => (finish = resolve)));
			const progress = vi.spyOn(bridge, "boardPackageProgress").mockResolvedValue({ bytes: 997e6 });
			await render(<BoardPackageList language="fr" t={t} packages={[avr, esp32, esp8266]} onChanged={vi.fn(async () => undefined)} />);
			const card = document.querySelector('[data-testid="package-esp32"]') as HTMLElement;
			expect(card.textContent).not.toContain("écrits sur le disque");

			await act(async () => button("Installer", card)?.click());
			await act(async () => {
				await vi.advanceTimersByTimeAsync(1600);
			});
			expect(progress).toHaveBeenCalled();
			expect(card.textContent).toContain("écrits sur le disque");
			expect(card.querySelector('[role="progressbar"]')).not.toBeNull();

			await act(async () => finish({ ok: true, message: "", details: "" }));
			expect(card.textContent).not.toContain("écrits sur le disque");
		} finally {
			vi.useRealTimers();
		}
	});

	it("asks for progress one question at a time, and without a total when the size is unknown (#365)", async () => {
		vi.useFakeTimers({ toFake: ["setTimeout", "clearTimeout"] });
		try {
			let answer: (value: { bytes: number }) => void = () => undefined;
			let finish: (value: Awaited<ReturnType<typeof bridge.boardPackageInstall>>) => void = () => undefined;
			vi.spyOn(bridge, "boardPackageInstall").mockReturnValue(new Promise((resolve) => (finish = resolve)));
			const progress = vi
				.spyOn(bridge, "boardPackageProgress")
				.mockReturnValue(new Promise((resolve) => (answer = resolve)));
			const unknownSize: BoardPackage = { ...esp32, downloadBytes: 0, diskBytes: 0 };
			await render(<BoardPackageList language="fr" t={t} packages={[avr, unknownSize]} onChanged={vi.fn(async () => undefined)} />);
			const card = document.querySelector('[data-testid="package-esp32"]') as HTMLElement;
			await act(async () => button("Installer", card)?.click());

			await act(async () => {
				await vi.advanceTimersByTimeAsync(6000); // the first question is still waiting
			});
			expect(progress).toHaveBeenCalledTimes(1);

			await act(async () => answer({ bytes: 5e6 }));
			expect(card.textContent).toContain("écrits sur le disque");
			expect(card.textContent).not.toContain("sur environ");
			expect(card.querySelector('[role="progressbar"]')).toBeNull();
			await act(async () => finish({ ok: true, message: "", details: "" })); // the install ends: nothing stays busy
		} finally {
			vi.useRealTimers();
		}
	});

	it("goes on without progress when the host cannot tell (#365)", async () => {
		vi.useFakeTimers({ toFake: ["setTimeout", "clearTimeout"] });
		try {
			let finish: (value: Awaited<ReturnType<typeof bridge.boardPackageInstall>>) => void = () => undefined;
			vi.spyOn(bridge, "boardPackageInstall").mockReturnValue(new Promise((resolve) => (finish = resolve)));
			vi.spyOn(bridge, "boardPackageProgress").mockRejectedValue(new Error("no host"));
			await render(<BoardPackageList language="fr" t={t} packages={[avr, esp32]} onChanged={vi.fn(async () => undefined)} />);
			const card = document.querySelector('[data-testid="package-esp32"]') as HTMLElement;
			await act(async () => button("Installer", card)?.click());
			await act(async () => {
				await vi.advanceTimersByTimeAsync(4000);
			});
			expect(card.textContent).not.toContain("écrits sur le disque");
			expect(button("Annuler l'installation")).toBeDefined(); // still installing, and still cancellable
			await act(async () => finish({ ok: true, message: "", details: "" }));
		} finally {
			vi.useRealTimers();
		}
	});

	it("does not offer to cancel a removal", async () => {
		let finish: (answer: Awaited<ReturnType<typeof bridge.boardPackageRemove>>) => void = () => undefined;
		vi.spyOn(bridge, "boardPackageRemove").mockReturnValue(new Promise((resolve) => (finish = resolve)));
		vi.spyOn(window, "confirm").mockReturnValue(true);
		await render(<BoardPackageList language="fr" t={t} packages={[avr, esp32, esp8266]} onChanged={async () => undefined} />);
		const card = document.querySelector('[data-testid="package-esp8266"]') as HTMLElement;
		await act(async () => button("Supprimer", card)?.click());
		expect(document.body.textContent).toContain("Suppression...");
		expect(button("Annuler l'installation")).toBeUndefined();
		await act(async () => finish({ ok: true, message: "", details: "" }));
	});

	it("keeps the dialog open when the install of the chosen board is cancelled", async () => {
		let finish: (answer: Awaited<ReturnType<typeof bridge.boardPackageInstall>>) => void = () => undefined;
		vi.spyOn(bridge, "boardPackageInstall").mockReturnValue(new Promise((resolve) => (finish = resolve)));
		const cancel = vi.spyOn(bridge, "boardPackageCancel").mockResolvedValue(undefined);
		const onInstalled = vi.fn(async () => undefined);
		await render(
			<BoardPackageDialog language="fr" t={t} boardId="esp32" packages={[avr, esp32]} onInstalled={onInstalled} onClose={() => undefined} />
		);
		await act(async () => button("Installer")?.click());
		await act(async () => button("Annuler l'installation")?.click());
		expect(cancel).toHaveBeenCalled();
		await act(async () => finish({ ok: false, cancelled: true, message: "", details: "" }));
		expect(onInstalled).not.toHaveBeenCalled();
		expect(document.body.textContent).toContain("installation annulée");
		expect(button("Installer")).toBeDefined(); // can be tried again
	});

	it("stays closed for a board that needs nothing", async () => {
		await render(
			<BoardPackageDialog language="fr" t={t} boardId="uno" packages={[avr]} onInstalled={async () => undefined} onClose={() => undefined} />
		);
		expect(button("Installer")).toBeUndefined();
	});

	// Audit #321: the settings list and the dialog each kept their own "working" flag, so one package
	// could be installed twice at once.
	it("refuses a second install while the other view is installing", async () => {
		let finish: () => void = () => undefined;
		const install = vi.spyOn(bridge, "boardPackageInstall").mockImplementation(
			() => new Promise((resolve) => (finish = () => resolve({ ok: true, message: "", details: "" })))
		);
		await render(
			<>
				<BoardPackageList language="fr" t={t} packages={[esp32]} onChanged={async () => undefined} />
				<BoardPackageDialog language="fr" t={t} boardId="esp32" packages={[esp32]} onInstalled={async () => undefined} onClose={() => undefined} />
			</>
		);
		const installButtons = () => [...document.querySelectorAll("button")].filter((item) => item.textContent === t("packages.install"));
		expect(installButtons().length).toBeGreaterThanOrEqual(2);
		await act(async () => installButtons()[0]?.click());
		expect(install).toHaveBeenCalledTimes(1);
		// The dialog's own button is off while the list installs.
		expect(installButtons().every((item) => item.disabled || item.hasAttribute("data-loading"))).toBe(true);
		await act(async () => installButtons().forEach((item) => item.click()));
		expect(install).toHaveBeenCalledTimes(1);
		await act(async () => finish());
	});
});
