// Optional board packages (ESP32, ESP8266...): the list in the settings (install, update,
// remove, with the sizes) and the question asked when a board needs a package not installed yet.
import { Alert, Badge, Button, Card, Code, Group, Loader, Modal, Progress, Stack, Text } from "@mantine/core";
import { useEffect, useState, useSyncExternalStore } from "react";

import { bridge, type BoardPackage } from "@/bridge";
import { findBoard, type Language } from "@/catalog";
import { describeError } from "@/describeError";
import type { MessageKey } from "@/i18n";

type Translate = (key: MessageKey, params?: Record<string, string>) => string;

/** A size for people, as the core writes it (decimal units): "1,9 Go" / "1.9 GB", "125 Mo" / "125 MB". */
export function formatSize(bytes: number, language: Language): string {
	const french = language === "fr";
	const rounded = (unit: number) => {
		const tenths = Math.round((bytes * 10) / unit);
		const whole = Math.floor(tenths / 10);
		return tenths < 100 && tenths % 10 !== 0 ? `${whole}${french ? "," : "."}${tenths % 10}` : String(whole);
	};
	if (bytes >= 1e9) return `${rounded(1e9)} ${french ? "Go" : "GB"}`;
	if (bytes >= 1e6) return `${rounded(1e6)} ${french ? "Mo" : "MB"}`;
	return `${Math.ceil(bytes / 1e3)} ${french ? "ko" : "kB"}`;
}

/** The package providing `boardId`, undefined when unknown (or outside the application). */
export function packageOf(packages: BoardPackage[] | null, boardId: string): BoardPackage | undefined {
	return packages?.find((candidate) => candidate.boards.includes(boardId));
}

/** True when `boardId` needs a package that is not installed (false while the list is unknown). */
export function needsPackage(packages: BoardPackage[] | null, boardId: string): boolean {
	const found = packageOf(packages, boardId);
	return found !== undefined && !found.shipped && found.installedVersion === "";
}

function boardNames(found: BoardPackage): string {
	return found.boards.map((id) => findBoard(id)?.name ?? id).join(", ");
}

// One install or removal at a time for the whole page: the list in the settings and the "board
// needs a package" dialog are two views of the same host job, and each used to keep its own flag.
let changing = false;
const changeListeners = new Set<() => void>();
const setChanging = (value: boolean) => {
	changing = value;
	changeListeners.forEach((listener) => listener());
};
const subscribeChanging = (listener: () => void) => {
	changeListeners.add(listener);
	return () => void changeListeners.delete(listener);
};
/** True while any view installs or removes a package. */
const useChanging = () => useSyncExternalStore(subscribeChanging, () => changing);

interface Message {
	ok: boolean;
	text: string;
	details?: string;
	/** The user stopped the install: told calmly, not as an error. */
	cancelled?: boolean;
}

/** Installs or removes a package; resolves to what to tell the user. */
async function change(found: BoardPackage, install: boolean, language: Language, t: Translate): Promise<Message> {
	if (changing) return { ok: false, text: t("packages.busy") };
	setChanging(true);
	try {
		const outcome = install
			? await bridge.boardPackageInstall(found.id, language)
			: await bridge.boardPackageRemove(found.id, language);
		if (outcome.ok) {
			// details: what a removal left behind (archives that could not be cleaned), empty otherwise.
			return {
				ok: true,
				text: t(install ? "packages.installed_done" : "packages.removed_done", { name: found.name }),
				details: outcome.details || undefined,
			};
		}
		if ("cancelled" in outcome && outcome.cancelled) {
			return { ok: false, cancelled: true, text: t("packages.cancelled", { name: found.name }) };
		}
		return { ok: false, text: outcome.message, details: outcome.details };
	} catch (error) {
		return { ok: false, text: describeError(error, t) };
	} finally {
		setChanging(false);
	}
}

const PROGRESS_POLL_MS = 1500;

/** What the install under way has written to the disk, so that a slow download is not taken for a hang. */
function InstallProgress({ t, language, expectedBytes }: { t: Translate; language: Language; expectedBytes: number }) {
	const [bytes, setBytes] = useState(0);
	useEffect(() => {
		let stopped = false;
		let timer: ReturnType<typeof setTimeout> | undefined;
		// The next question is asked once the previous one answered: a slow host never piles them up.
		const poll = () => {
			void Promise.resolve() // also catches a host function that throws at once (outside the application)
				.then(() => bridge.boardPackageProgress())
				.then((progress) => {
					const written = progress?.bytes;
					// Never goes back: an install only writes more.
					if (!stopped && typeof written === "number" && Number.isFinite(written)) {
						setBytes((current) => Math.max(current, written));
					}
				})
				.catch(() => undefined) // between two installs, or outside the application: nothing to show
				.finally(() => {
					if (!stopped) timer = setTimeout(poll, PROGRESS_POLL_MS);
				});
		};
		timer = setTimeout(poll, PROGRESS_POLL_MS);
		return () => {
			stopped = true;
			clearTimeout(timer);
		};
	}, []);
	if (bytes <= 0) return null;
	const percent = expectedBytes > 0 ? Math.min(99, Math.round((bytes / expectedBytes) * 100)) : 0;
	return (
		<Stack gap={4}>
			{expectedBytes > 0 && <Progress value={percent} size="sm" aria-label={t("packages.progress_label")} />}
			<Text size="xs" c="dimmed">
				{expectedBytes > 0
					? t("packages.progress", { done: formatSize(bytes, language), total: formatSize(expectedBytes, language) })
					: t("packages.progress_unknown", { done: formatSize(bytes, language) })}
			</Text>
		</Stack>
	);
}

/** Stops the install under way; the install itself answers `cancelled`, which is what the user is told. */
function CancelInstall({ t, onError }: { t: Translate; onError(error: unknown): void }) {
	const [asked, setAsked] = useState(false);
	return (
		<Button
			size="xs"
			variant="default"
			disabled={asked}
			onClick={() => {
				setAsked(true);
				void bridge.boardPackageCancel().catch((error: unknown) => {
					setAsked(false);
					onError(error);
				});
			}}
		>
			{t("packages.cancel")}
		</Button>
	);
}

function MessageAlert({ message }: { message: Message }) {
	return (
		<Alert color={message.ok ? "green" : message.cancelled ? "gray" : "red"} variant="light" p="xs">
			<Text size="sm" style={{ whiteSpace: "pre-line" }}>
				{message.text}
			</Text>
			{message.details && (
				<Code block mt={6} style={{ maxHeight: 120, overflow: "auto" }}>
					{message.details}
				</Code>
			)}
		</Alert>
	);
}

interface BoardPackageListProps {
	language: Language;
	t: Translate;
	/** Null while the list is read (or outside the application). */
	packages: BoardPackage[] | null;
	/** Something was installed or removed: read the list again. */
	onChanged(): Promise<void>;
}

/** The packages with their state and sizes, and the buttons to install, update or remove them. */
export function BoardPackageList({ language, t, packages, onChanged }: BoardPackageListProps) {
	/** The package being installed or removed. */
	const [working, setWorking] = useState<{ id: string; install: boolean } | null>(null);
	const [message, setMessage] = useState<Message | null>(null);
	const otherChanging = useChanging();

	const run = async (found: BoardPackage, install: boolean) => {
		if (!install && !window.confirm(t("packages.confirm_remove", { name: found.name, size: formatSize(found.diskBytes, language) }))) {
			return;
		}
		setWorking({ id: found.id, install });
		setMessage(null);
		setMessage(await change(found, install, language, t));
		setWorking(null);
		await onChanged();
	};

	if (packages === null) {
		return (
			<Group gap="xs">
				<Loader size="xs" />
				<Text size="sm">{t("packages.loading")}</Text>
			</Group>
		);
	}
	return (
		<Stack gap="xs">
			{packages.map((found) => {
				const installed = found.installedVersion !== "";
				const busy = working?.id === found.id;
				return (
					<Card key={found.id} withBorder padding="xs" data-testid={`package-${found.id}`}>
						<Group justify="space-between" wrap="nowrap" align="flex-start">
							<Stack gap={2} style={{ minWidth: 0 }}>
								<Group gap={6}>
									<Text fw={600} size="sm">
										{found.name}
									</Text>
									{installed && !found.shipped && (
										<Badge color="green" variant="light">
											{t("packages.badge_installed")}
										</Badge>
									)}
								</Group>
								<Text size="xs" c="dimmed">
									{boardNames(found)}
								</Text>
								<Text size="xs">
									{found.shipped
										? t("packages.shipped")
										: installed
											? t("packages.installed", { version: found.installedVersion, size: formatSize(found.diskBytes, language) })
											: t("packages.available", {
													download: formatSize(found.downloadBytes, language),
													disk: formatSize(found.diskBytes, language),
												})}
								</Text>
								{installed && found.downloadBytes > 0 && (
									<Text size="xs" c="blue">
										{t("packages.update_available", { version: found.version, size: formatSize(found.downloadBytes, language) })}
									</Text>
								)}
								{busy && (
									<Group gap="xs">
										<Loader size="xs" />
										<Text size="xs">{t(working?.install ? "packages.installing" : "packages.removing")}</Text>
									</Group>
								)}
								{busy && working?.install && (
									<InstallProgress t={t} language={language} expectedBytes={found.downloadBytes + found.diskBytes} />
								)}
								{busy && working?.install && (
									<CancelInstall t={t} onError={(error) => setMessage({ ok: false, text: describeError(error, t) })} />
								)}
							</Stack>
							{!found.shipped && (
								<Group gap={6} wrap="nowrap">
									{installed && found.downloadBytes > 0 && (
										<Button size="xs" variant="light" disabled={working !== null || otherChanging} onClick={() => void run(found, true)}>
											{t("packages.update")}
										</Button>
									)}
									{installed ? (
										<Button size="xs" variant="default" disabled={working !== null || otherChanging} onClick={() => void run(found, false)}>
											{t("packages.remove")}
										</Button>
									) : (
										<Button size="xs" disabled={working !== null || otherChanging} onClick={() => void run(found, true)}>
											{t("packages.install")}
										</Button>
									)}
								</Group>
							)}
						</Group>
					</Card>
				);
			})}
			{message && <MessageAlert message={message} />}
		</Stack>
	);
}

interface BoardPackageDialogProps {
	language: Language;
	t: Translate;
	/** The board that needs a package (null: closed). */
	boardId: string | null;
	packages: BoardPackage[] | null;
	/** Installed: read the list again, then go on (Check, Upload or Live asked before). */
	onInstalled(): Promise<void>;
	onClose(): void;
}

/** Offers to install the package of a board, with its size; the board stays chosen either way. */
export function BoardPackageDialog({ language, t, boardId, packages, onInstalled, onClose }: BoardPackageDialogProps) {
	const [working, setWorking] = useState(false);
	const [message, setMessage] = useState<Message | null>(null);
	const otherChanging = useChanging();
	// Closes by itself once the package is installed (the list read again says so).
	const found = boardId && needsPackage(packages, boardId) ? packageOf(packages, boardId) : undefined;

	const close = () => {
		if (working) return;
		setMessage(null);
		onClose();
	};
	const install = async () => {
		if (!found) return;
		setWorking(true);
		setMessage(null);
		const outcome = await change(found, true, language, t);
		setWorking(false);
		if (outcome.ok) {
			await onInstalled();
		} else {
			setMessage(outcome);
		}
	};

	return (
		<Modal
			opened={found !== undefined}
			onClose={close}
			title={t("packages.ask_title")}
			centered
			closeOnClickOutside={!working}
			closeOnEscape={!working}
			withCloseButton={!working}
		>
			{found && (
				<Stack gap="sm">
					<Text size="sm">
						{t("packages.ask", {
							board: findBoard(boardId ?? "")?.name ?? boardId ?? "",
							name: found.name,
							download: formatSize(found.downloadBytes, language),
							disk: formatSize(found.diskBytes, language),
						})}
					</Text>
					<Text size="xs" c="dimmed">
						{t("packages.ask_sim")}
					</Text>
					{working && (
						<Group gap="xs">
							<Loader size="xs" />
							<Text size="sm">{t("packages.installing")}</Text>
						</Group>
					)}
					{working && <InstallProgress t={t} language={language} expectedBytes={found.downloadBytes + found.diskBytes} />}
					{working && <CancelInstall t={t} onError={(error) => setMessage({ ok: false, text: describeError(error, t) })} />}
					{message && <MessageAlert message={message} />}
					<Group justify="flex-end" gap="sm">
						<Button variant="default" disabled={working} onClick={close}>
							{t("packages.ask_later")}
						</Button>
						<Button loading={working} disabled={otherChanging && !working} onClick={() => void install()}>
							{t("packages.install")}
						</Button>
					</Group>
				</Stack>
			)}
		</Modal>
	);
}
