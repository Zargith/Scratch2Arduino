import { Alert, Button, Code, Divider, Group, Modal, PasswordInput, Stack, Text, TextInput, Title } from "@mantine/core";
import { IconWifi } from "@tabler/icons-react";
import { useEffect, useState } from "react";

import { bridge, type WifiSetup } from "@/bridge";
import type { Language } from "@/catalog";
import { FirmwareQuestion } from "@/FirmwareQuestion";
import { describeError } from "@/describeError";
import type { MessageKey } from "@/i18n";
import { ACCESS_POINT_PASSWORD } from "@/wifi";

/** What is sent to the board: kept with the question, so that the agreement is for this board. */
interface WifiRequest {
	port: string;
	boardId: string;
	name: string;
	password: string;
}

interface WifiDialogProps {
	opened: boolean;
	language: Language;
	boardId: string;
	/** The board's USB port (the home network is sent over the cable), null when none. */
	usbPort: string | null;
	t(key: MessageKey, params?: Record<string, string>): string;
	/** The board joined the home network at this address. */
	onJoined(address: string): void;
	onClose(): void;
}

/** How to reach an ESP32 over Wi-Fi: its own network, or the home network sent over USB. */
export function WifiDialog({ opened, language, boardId, usbPort, t, onJoined, onClose }: WifiDialogProps) {
	const [name, setName] = useState("");
	const [password, setPassword] = useState("");
	const [busy, setBusy] = useState(false);
	const [result, setResult] = useState<{ ok: boolean; message: string } | null>(null);
	/** The board needs the Live program: the request to send again once the user agrees (issue #306). */
	const [firmwareAsk, setFirmwareAsk] = useState<{ request: WifiRequest; message: string } | null>(null);
	/** The user said no to the Live program: nothing was sent. */
	const [declined, setDeclined] = useState(false);

	// A question or an answer is about one board: closing the window or changing the board drops it.
	useEffect(() => {
		setFirmwareAsk(null);
		setDeclined(false);
		setResult(null);
	}, [opened, boardId, usbPort]);

	const send = async (request: WifiRequest, mayUploadFirmware = false) => {
		setBusy(true);
		setResult(null);
		setFirmwareAsk(null);
		setDeclined(false);
		try {
			const setup: WifiSetup = await bridge.wifiSetup(
				request.port,
				request.name,
				request.password,
				request.boardId,
				language,
				mayUploadFirmware
			);
			if (setup.needsFirmware) {
				setFirmwareAsk({ request, message: setup.message });
				return;
			}
			setResult({ ok: setup.ok, message: setup.message });
			if (setup.ok && setup.address) onJoined(setup.address);
		} catch (error) {
			setResult({ ok: false, message: describeError(error, t) });
		} finally {
			setBusy(false);
		}
	};
	const sendNetwork = (networkName: string, networkPassword: string) => {
		if (usbPort) void send({ port: usbPort, boardId, name: networkName, password: networkPassword });
	};
	const asking = firmwareAsk !== null;

	return (
		<Modal
			opened={opened}
			onClose={busy ? () => undefined : onClose}
			title={
				<Group gap="xs">
					<IconWifi size={20} />
					<Text fw={700}>{t("wifi.title")}</Text>
				</Group>
			}
			size="lg"
		>
			<Stack gap="sm">
				<Text size="sm" c="dimmed">
					{t("wifi.first_time")}
				</Text>
				<Title order={5}>{t("wifi.access_point_title")}</Title>
				<Text size="sm">{t("wifi.access_point_help")}</Text>
				<Group gap="xs">
					<Text size="sm">{t("wifi.password")} :</Text>
					<Code>{ACCESS_POINT_PASSWORD}</Code>
				</Group>
				<Divider my="xs" />
				<Title order={5}>{t("wifi.home_title")}</Title>
				<Text size="sm">{t("wifi.home_help")}</Text>
				<TextInput
					label={t("wifi.name")}
					value={name}
					onChange={(event) => setName(event.currentTarget.value)}
					disabled={busy || asking}
					autoComplete="off"
				/>
				<PasswordInput
					label={t("wifi.password")}
					value={password}
					onChange={(event) => setPassword(event.currentTarget.value)}
					disabled={busy || asking}
				/>
				{!usbPort && (
					<Alert color="yellow" variant="light">
						{t("wifi.no_usb")}
					</Alert>
				)}
				<Group justify="space-between">
					<Button variant="subtle" color="gray" disabled={!usbPort || busy} onClick={() => sendNetwork("", "")}>
						{t("wifi.forget")}
					</Button>
					<Button loading={busy} disabled={!usbPort || name.trim() === ""} onClick={() => sendNetwork(name.trim(), password)}>
						{t("wifi.send")}
					</Button>
				</Group>
				{busy && (
					<Text size="sm" c="dimmed">
						{t("wifi.sending")}
					</Text>
				)}
				{firmwareAsk && !busy && (
					<FirmwareQuestion
						message={firmwareAsk.message}
						t={t}
						onSend={() => void send(firmwareAsk.request, true)}
						onCancel={() => {
							setFirmwareAsk(null);
							setDeclined(true);
						}}
					/>
				)}
				{declined && (
					<Text size="sm" c="dimmed">
						{t("setup.nothing_sent")}
					</Text>
				)}
				{result && (
					<Alert color={result.ok ? "green" : "orange"} variant="light">
						{result.message}
					</Alert>
				)}
			</Stack>
		</Modal>
	);
}
