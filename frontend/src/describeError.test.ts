import { afterEach, describe, expect, it, vi } from "vitest";

import { HostMissingError } from "@/bridge";
import { describeError } from "@/describeError";
import { translate, type MessageKey } from "@/i18n";
import { HostAnswerError } from "@/payloads";

const t = (key: MessageKey, params?: Record<string, string>) => translate("en", key, params);

afterEach(() => vi.restoreAllMocks());

// Audit #322: dialogs showed "TypeError: ..." or "HostAnswerError: unexpected answer from ...".
describe("describeError", () => {
	it("tells a missing host and a wrong answer in words", () => {
		expect(describeError(new HostMissingError(), t)).toBe(t("status.no_host"));
		expect(describeError(new HostAnswerError("emb_wiring"), t)).toBe(t("status.host_answer"));
	});

	it("keeps the message the host wrote for the user", () => {
		expect(describeError("Le port est occupé.", t)).toBe("Le port est occupé.");
	});

	it("keeps the sentence of a plain Error", () => {
		expect(describeError(new Error("GitHub answered 500"), t)).toBe("GitHub answered 500");
	});

	it("never shows the text of a JavaScript error", () => {
		const log = vi.spyOn(console, "error").mockImplementation(() => undefined);
		const text = describeError(new TypeError("Cannot read properties of undefined"), t);

		expect(text).toBe(t("status.unexpected"));
		expect(text).not.toContain("TypeError");
		expect(log).toHaveBeenCalled();
		expect(describeError(undefined, t)).toBe(t("status.unexpected"));
	});
});
