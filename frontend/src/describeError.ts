// One place that turns what a failed call threw into a sentence for the child (audit #322). The
// host rejects with a message already written for the user (a string); anything else is a bug of
// the page or an answer in the wrong shape, whose "TypeError: ..." text is of no use to anyone.
import { HostMissingError } from "@/bridge";
import type { MessageKey } from "@/i18n";
import { HostAnswerError } from "@/payloads";

type Translate = (key: MessageKey, params?: Record<string, string>) => string;

/** The text to show for a caught error; the raw error goes to the console. */
export function describeError(error: unknown, t: Translate): string {
	if (error instanceof HostMissingError) return t("status.no_host");
	if (error instanceof HostAnswerError) return t("status.host_answer");
	if (typeof error === "string" && error !== "") return error;
	// A plain Error carries a sentence written on purpose; TypeError, RangeError... are bugs, not sentences.
	if (error instanceof Error && error.name === "Error" && error.message !== "") return error.message;
	console.error("unexpected error", error);
	return t("status.unexpected");
}
