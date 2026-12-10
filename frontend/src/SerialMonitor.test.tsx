import { act } from "react";
import { afterEach, describe, expect, it, vi } from "vitest";

import type { HostFunctions } from "@/bridge";
import { translate, type MessageKey } from "@/i18n";
import { OPEN_TIMEOUT, SerialMonitor } from "@/SerialMonitor";
import { clearHost, installHost, waitUntil } from "@/test/app";
import { button, input, renderUi, typeInto, type Rendered } from "@/test/render";

let rendered: Rendered | null = null;
afterEach(() => {
	rendered?.unmount();
	rendered = null;
	clearHost();
});

const t = (key: MessageKey, params?: Record<string, string>) => translate("fr", key, params);

/** A board on COM3 that has printed `lines`; what the editor sends is kept in `sent`. */
function board(lines: string[], options: { openMessage?: string; sendFails?: boolean } = {}) {
	const calls = { opened: [] as Parameters<HostFunctions["s2a_monitor_open"]>[], sent: [] as string[], closed: 0 };
	installHost({
		s2a_hello: async () => ({ language: "fr", version: "test" }),
		s2a_monitor_open: async (...args: Parameters<HostFunctions["s2a_monitor_open"]>) => {
			calls.opened.push(args);
			return options.openMessage ? { ok: false, message: options.openMessage } : { ok: true };
		},
		s2a_monitor_state: async () => ({ open: true, lines }),
		s2a_monitor_send: async (line: string) => {
			if (options.sendFails) throw new Error("Le port est fermé.");
			calls.sent.push(line);
		},
		s2a_monitor_close: async () => {
			calls.closed += 1;
		},
	});
	return calls;
}

function show(props: { busy?: boolean; onError?: (message: string) => void } = {}) {
	const element = (busy: boolean) => (
		<SerialMonitor
			t={t}
			language="fr"
			port="COM3"
			live={false}
			liveLines={[]}
			busy={busy}
			onError={props.onError ?? vi.fn()}
			onClose={vi.fn()}
		/>
	);
	rendered = renderUi(element(props.busy ?? false));
	return { setBusy: (busy: boolean) => rendered?.update(element(busy)) };
}

// Audit #201: the serial monitor had no test.
describe("SerialMonitor", () => {
	it("connects to the board, shows what it prints and sends a line", async () => {
		const calls = board(["Bonjour", "Température : 21"]);
		show();
		act(() => button("Connecter")!.click());
		await waitUntil(() => document.body.textContent!.includes("Température : 21"), "the board's lines");
		expect(calls.opened).toEqual([["COM3", 9600, "fr"]]);

		const field = input("Texte à envoyer à la carte")!;
		typeInto(field, "allume");
		act(() => button("Envoyer")!.click());
		await waitUntil(() => calls.sent.length > 0, "the line sent");
		expect(calls.sent).toEqual(["allume"]);
		expect(field.value).toBe("");
	});

	it("gives back a line that could not be sent and says why (#190)", async () => {
		board([], { sendFails: true });
		const onError = vi.fn();
		show({ onError });
		act(() => button("Connecter")!.click());
		await waitUntil(() => !input("Texte à envoyer à la carte")!.disabled, "the connection");
		typeInto(input("Texte à envoyer à la carte")!, "allume");
		act(() => button("Envoyer")!.click());
		await waitUntil(() => onError.mock.calls.length > 0, "the error");
		expect(onError).toHaveBeenCalledWith("Le port est fermé.");
		expect(input("Texte à envoyer à la carte")!.value).toBe("allume");
	});

	it("says why the port could not be opened and offers to connect again", async () => {
		board([], { openMessage: "Impossible d'utiliser le port de la carte." });
		const onError = vi.fn();
		show({ onError });
		act(() => button("Connecter")!.click());
		await waitUntil(() => onError.mock.calls.length > 0, "the error");
		expect(onError.mock.calls[0]![0]).toBe("Impossible d'utiliser le port de la carte.");
		await waitUntil(() => button("Connecter") !== undefined, "the Connect button");
	});

	it("waits for an upload to end before connecting", async () => {
		const calls = board(["prêt"]);
		const { setBusy } = show({ busy: true });
		act(() => button("Connecter")!.click());
		await act(async () => new Promise((done) => setTimeout(done, 100)));
		expect(calls.opened).toHaveLength(0);
		expect(document.body.textContent).toContain("En pause pendant l'envoi du programme...");
		setBusy(false);
		await waitUntil(() => document.body.textContent!.includes("prêt"), "the connection after the upload");
		expect(calls.opened).toHaveLength(1);
	});

	// #319: a poll every 200 ms whatever the answers: slow answers piled up.
	it("asks the board again only once it answered", async () => {
		let inFlight = 0;
		let most = 0;
		let asked = 0;
		board([]);
		window.s2a_monitor_state = async () => {
			asked += 1;
			inFlight += 1;
			most = Math.max(most, inFlight);
			await new Promise((done) => setTimeout(done, 500));
			inFlight -= 1;
			return { open: true, lines: ["lent"] };
		};
		show();
		act(() => button("Connecter")!.click());
		await waitUntil(() => asked >= 3, "three questions to the board", 10_000);
		expect(most).toBe(1);
	});

	// #319: the port opened while the monitor stopped wanting it was left open on the host.
	it("frees a port that opened after the connection was no longer wanted", async () => {
		const calls = board(["prêt"]);
		const opens: ((answer: { ok: boolean }) => void)[] = [];
		window.s2a_monitor_open = (...args: Parameters<HostFunctions["s2a_monitor_open"]>) => {
			calls.opened.push(args);
			return new Promise((done) => opens.push(done));
		};
		const { setBusy } = show();
		act(() => button("Connecter")!.click());
		await waitUntil(() => opens.length === 1, "the port being opened");
		setBusy(true); // an upload takes the port while it opens
		await act(async () => opens[0]!({ ok: true }));
		await waitUntil(() => calls.closed === 1, "the port freed");
		setBusy(false);
		await waitUntil(() => opens.length === 2, "the port opened again");
		await act(async () => opens[1]!({ ok: true }));
		await waitUntil(() => document.body.textContent!.includes("prêt"), "the connection");
		expect(calls.closed).toBe(1);
	});

	// #319: an opening the host never answered blocked every later one.
	it("gives up an opening that never answers, says so, and connects again", async () => {
		vi.useFakeTimers({ shouldAdvanceTime: true });
		try {
			const calls = board(["prêt"]);
			let late: (answer: { ok: boolean }) => void = () => undefined;
			window.s2a_monitor_open = (...args: Parameters<HostFunctions["s2a_monitor_open"]>) => {
				calls.opened.push(args);
				return calls.opened.length === 1 ? new Promise((done) => (late = done)) : Promise.resolve({ ok: true });
			};
			const onError = vi.fn();
			show({ onError });
			act(() => button("Connecter")!.click());
			await waitUntil(() => calls.opened.length === 1, "the port being opened");
			await act(async () => vi.advanceTimersByTimeAsync(OPEN_TIMEOUT));
			await waitUntil(() => onError.mock.calls.length > 0, "the error");
			expect(onError).toHaveBeenCalledWith(t("monitor.no_answer"));

			// The host opens the port at last: nothing in the editor wants it, so it is freed.
			await act(async () => late({ ok: true }));
			await waitUntil(() => calls.closed === 1, "the late port freed");

			act(() => button("Connecter")!.click());
			await waitUntil(() => document.body.textContent!.includes("prêt"), "the connection");
			expect(calls.opened).toHaveLength(2);
		} finally {
			vi.useRealTimers();
		}
	});

	// #319: a failed read of the port reconnected in a loop, without a word.
	it("says why the board can no longer be read, and waits for Connect", async () => {
		const calls = board([]);
		window.s2a_monitor_state = async () => {
			throw new Error("Le port a disparu.");
		};
		const onError = vi.fn();
		show({ onError });
		act(() => button("Connecter")!.click());
		await waitUntil(() => onError.mock.calls.length > 0, "the error");
		expect(onError).toHaveBeenCalledWith("Le port a disparu.");
		await waitUntil(() => button("Connecter") !== undefined, "the Connect button");
		await act(async () => new Promise((done) => setTimeout(done, 300)));
		expect(calls.opened).toHaveLength(1); // no reconnection by itself
	});

	it("frees the port when it is closed", async () => {
		const calls = board(["connectée"]);
		show();
		act(() => button("Connecter")!.click());
		await waitUntil(() => document.body.textContent!.includes("connectée"), "the connection");
		expect(calls.closed).toBe(0);
		rendered?.unmount();
		rendered = null;
		await waitUntil(() => calls.closed > 0, "the port closed");
	});
});
