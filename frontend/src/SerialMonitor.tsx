// Serial monitor panel. Outside Live mode it connects to the board's port and shows what the
// board prints (Serial.println); in Live mode it shows what the blocks write instead, since the
// Live mode already uses the port. Uploading frees the port: the monitor pauses, then
// reconnects by itself once the upload is over.
import { ActionIcon, Button, Card, CloseButton, Group, ScrollArea, Select, Text, TextInput, Tooltip } from "@mantine/core";
import { IconPlugConnected, IconPlugConnectedX, IconSend, IconTrash } from "@/theme/icons";
import { useEffect, useRef, useState } from "react";

import { bridge, type OutputLine, hasHost } from "@/bridge";
import type { Language } from "@/catalog";
import { FoldButton } from "@/FoldButton";
import { describeError } from "@/describeError";
import type { MessageKey } from "@/i18n";

const bauds = [9600, 19200, 57600, 115200];
/** Time given to the host to open the port: an opening that never answers must not block the next ones. */
export const OPEN_TIMEOUT = 10_000;

/** Frees the port; does nothing in a plain browser (pnpm dev), where the host is missing. */
const closePort = () => {
	if (hasHost()) void bridge.monitorClose().catch(() => undefined);
};

/**
 * Opens the port, or fails with `noAnswer` once OPEN_TIMEOUT passed. A port the host opens after that
 * is closed again: nothing in the editor would close it.
 */
function openInTime(port: string, baud: number, language: Language, noAnswer: string) {
	let timedOut = false;
	const opening = bridge.monitorOpen(port, baud, language);
	void opening
		.then((opened) => {
			if (timedOut && opened.ok) void bridge.monitorClose().catch(() => undefined);
		})
		.catch(() => undefined);
	let timer: ReturnType<typeof setTimeout> | undefined;
	const timeout = new Promise<never>((_, fail) => {
		timer = setTimeout(() => {
			timedOut = true;
			fail(noAnswer);
		}, OPEN_TIMEOUT);
	});
	return Promise.race([opening, timeout]).finally(() => clearTimeout(timer));
}

interface SerialMonitorProps {
	t: (key: MessageKey, params?: Record<string, string>) => string;
	language: Language;
	port: string | null;
	/** Live mode running: show its output, do not touch the port. */
	live: boolean;
	liveLines: OutputLine[];
	/** An upload is using the port. */
	busy: boolean;
	onError: (message: string, details?: string) => void;
	onClose: () => void;
}

export function SerialMonitor({ t, language, port, live, liveLines, busy, onError, onClose }: SerialMonitorProps) {
	const [baud, setBaud] = useState(bauds[0] ?? 9600);
	/** Folded to its title bar (the connection and the lines are kept). */
	const [folded, setFolded] = useState(false);
	/** The user wants to be connected (kept while an upload pauses the connection). */
	const [wanted, setWanted] = useState(false);
	const [connected, setConnected] = useState(false);
	const [lines, setLines] = useState<string[]>([]);
	const [input, setInput] = useState("");
	const viewport = useRef<HTMLDivElement>(null);
	const report = useRef(onError);
	report.current = onError;
	/** The last port opening: the next one waits for it, so that a freed port is not closed again. */
	const opening = useRef<Promise<unknown>>(Promise.resolve());
	const noAnswer = useRef("");
	noAnswer.current = t("monitor.no_answer");
	/** The latest `t`, for the effects below (they must not restart when only the text function changes). */
	const translate = useRef(t);
	translate.current = t;

	// Connect when wanted and the port is free; the bridge closes it for uploads and Live mode.
	useEffect(() => {
		if (!wanted || connected || live || busy || !port || !hasHost()) return;
		let cancelled = false;
		opening.current = opening.current
			.then(async () => {
				if (cancelled) return;
				const opened = await openInTime(port, baud, language, noAnswer.current);
				if (cancelled) {
					// Opened when no longer wanted (Disconnect, upload, other port): free it, else the
					// host keeps it open and the next opening fails (#319).
					if (opened.ok) await bridge.monitorClose().catch(() => undefined);
					return;
				}
				if (opened.ok) setConnected(true);
				else {
					setWanted(false);
					report.current(opened.message ?? "", opened.details);
				}
			})
			.catch((error: unknown) => {
				if (cancelled) return;
				setWanted(false);
				report.current(describeError(error, translate.current));
			});
		return () => {
			cancelled = true;
		};
	}, [wanted, connected, live, busy, port, baud, language]);

	// While connected: read what arrived.
	useEffect(() => {
		if (!connected) return;
		// Each question starts once the previous one answered; an answer after the end is dropped (#319).
		let stopped = false;
		let timer: ReturnType<typeof setTimeout> | undefined;
		const poll = () => {
			void bridge
				.monitorState()
				.then((state) => {
					if (stopped) return;
					if (state.lines) setLines(state.lines);
					if (!state.open) {
						stopped = true;
						setConnected(false);
						if (state.message) {
							setWanted(false);
							report.current(state.message, state.details);
						}
					}
				})
				.catch((error: unknown) => {
					if (stopped) return;
					stopped = true;
					// Said once, and no silent reconnection loop: the child connects again (#319).
					setConnected(false);
					setWanted(false);
					report.current(describeError(error, translate.current));
				})
				.finally(() => {
					if (!stopped) timer = setTimeout(poll, 200);
				});
		};
		timer = setTimeout(poll, 200);
		return () => {
			stopped = true;
			clearTimeout(timer);
		};
	}, [connected]);

	// An upload or the Live mode takes the port.
	useEffect(() => {
		if (busy || live) setConnected(false);
	}, [busy, live]);

	// Closing the panel frees the port.
	useEffect(() => closePort, []);

	// After a Live session the panel keeps its output (an error to read) until the monitor connects.
	const showLive = live || (!wanted && liveLines.length > 0);
	const shown: OutputLine[] = showLive ? liveLines : lines.map((text) => ({ text, error: false }));
	useEffect(() => {
		viewport.current?.scrollTo({ top: viewport.current.scrollHeight });
	}, [shown]);

	const disconnect = () => {
		setWanted(false);
		setConnected(false);
		closePort();
	};

	const send = () => {
		if (!connected || input === "") return;
		const text = input;
		setInput("");
		// Not sent: the text comes back so that it is not lost, and the reason is told (#190).
		void bridge.monitorSend(text).catch((error: unknown) => {
			setInput((current) => (current === "" ? text : current));
			report.current(describeError(error, t));
		});
	};

	return (
		<Card withBorder shadow="sm" w={360} style={{ display: "flex", flexDirection: "column", gap: 8 }}>
			<Group justify="space-between" wrap="nowrap">
				<Text fw={700} size="sm">
					{t("monitor.title")}
				</Text>
				<Group gap={4} wrap="nowrap">
					<FoldButton folded={folded} onToggle={() => setFolded(!folded)} t={t} />
					<Tooltip label={t("monitor.close")}>
						<CloseButton size="sm" title="" aria-label={t("monitor.close")} onClick={onClose} />
					</Tooltip>
				</Group>
			</Group>
			<div style={{ display: folded ? "none" : "flex", flexDirection: "column", gap: 8 }}>
			{live ? (
				<Text size="xs" c="dimmed">
					{t("monitor.live")}
				</Text>
			) : (
				<Group gap="xs" wrap="nowrap">
					<Select
						aria-label={t("monitor.speed")}
						data={bauds.map((value) => ({ value: String(value), label: t("monitor.speed_option", { value: String(value) }) }))}
						value={String(baud)}
						onChange={(value) => value && setBaud(Number(value))}
						disabled={wanted}
						allowDeselect={false}
						size="xs"
						w={130}
					/>
					{wanted ? (
						<Button size="xs" variant="light" color="pink" leftSection={<IconPlugConnectedX size={14} />} onClick={disconnect}>
							{t("monitor.disconnect")}
						</Button>
					) : (
						<Button
							size="xs"
							variant="light"
							leftSection={<IconPlugConnected size={14} />}
							disabled={!port}
							onClick={() => setWanted(true)}
						>
							{t("monitor.connect")}
						</Button>
					)}
					<Tooltip label={t("monitor.clear")}>
						<ActionIcon variant="default" size="md" ml="auto" aria-label={t("monitor.clear")} onClick={() => setLines([])}>
							<IconTrash size={14} />
						</ActionIcon>
					</Tooltip>
				</Group>
			)}
			{!live && wanted && busy && (
				<Text size="xs" c="dimmed">
					{t("monitor.paused")}
				</Text>
			)}
			<ScrollArea h={220} viewportRef={viewport} viewportProps={{ tabIndex: 0 }} type="auto" style={{ background: "var(--mantine-color-default-hover)", borderRadius: 4 }}>
				{/* One log, always there (a live region added with its first lines is often not read), that
				   announces new lines only (audit #211). */}
				<Text
					role="log"
					aria-label={t("monitor.title")}
					aria-relevant="additions"
					size="xs"
					p="xs"
					style={{ fontFamily: "var(--mantine-font-family-monospace)", whiteSpace: "pre-wrap", wordBreak: "break-word" }}
				>
					{shown.length === 0 ? (
						<Text span size="xs" c="dimmed" style={{ fontFamily: "inherit" }}>
							{t("monitor.empty")}
						</Text>
					) : (
						shown.map((line, index) =>
							line.error ? (
								// The error output: red, and marked so that it is not told by the colour only.
								<span key={index} style={{ color: "var(--mantine-color-red-text)", display: "block" }}>
									{`! ${line.text}`}
								</span>
							) : (
								<span key={index} style={{ display: "block" }}>
									{line.text}
								</span>
							)
						)
					)}
				</Text>
			</ScrollArea>
			{!live && (
				<Group gap="xs" wrap="nowrap">
					<TextInput
						aria-label={t("monitor.placeholder")}
						placeholder={t("monitor.placeholder")}
						value={input}
						onChange={(event) => setInput(event.currentTarget.value)}
						onKeyDown={(event) => event.key === "Enter" && send()}
						disabled={!connected}
						size="xs"
						style={{ flex: 1 }}
					/>
					<Tooltip label={t("monitor.send")}>
						<ActionIcon variant="filled" size="md" aria-label={t("monitor.send")} disabled={!connected || input === ""} onClick={send}>
							<IconSend size={14} />
						</ActionIcon>
					</Tooltip>
				</Group>
			)}
			</div>
		</Card>
	);
}
