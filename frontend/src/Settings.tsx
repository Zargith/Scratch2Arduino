// Settings window (gear button): language, theme, updates, optional boards. Kept by the host in
// settings.json (the boards are what arduino-cli has installed).
import { Button, Checkbox, Code, Group, Modal, SegmentedControl, Stack, Text, Title } from "@mantine/core";
import { useState } from "react";

import { BoardPackageList } from "@/BoardPackages";
import { bridge, type BoardPackage, type Settings as SavedSettings } from "@/bridge";
import type { Language } from "@/catalog";
import type { MessageKey } from "@/i18n";
import { reportUrl } from "@/report";
import { findUpdate, platform, type Release } from "@/updates";

interface SettingsProps {
	opened: boolean;
	language: Language;
	t(key: MessageKey, params?: Record<string, string>): string;
	/** Installed version ("" outside the application). */
	version: string;
	/** Name of the chosen board, put in a problem report. */
	board: string;
	settings: SavedSettings;
	/** Optional board packages, null while read (or outside the application: the section is hidden). */
	boardPackages: BoardPackage[] | null;
	/** A package was installed or removed: read the list again. */
	onBoardPackagesChanged(): Promise<void>;
	/** Outside the application there is nothing to install. */
	hasHost: boolean;
	onLanguage(language: Language): void;
	onSettings(settings: SavedSettings): void;
	/** Newer release already found (at start-up, even when its notice was put off with "Later"). */
	update: Release | null;
	/** A newer release was found by "Check now". */
	onUpdate(release: Release): void;
	/** Windows: the installer is being downloaded (button loading), or why it failed. */
	installing: boolean;
	installError: string;
	/** Downloads and starts the installer (asks first to save the project). */
	onInstall(release: Release): void;
	onClose(): void;
	/** A call failed (a link that does not open): told to the user instead of a button doing nothing. */
	onError(error: unknown): void;
}

type Check =
	| { kind: "idle" }
	| { kind: "checking" }
	| { kind: "up_to_date" }
	| { kind: "failed" }
	| { kind: "found"; release: Release };

export function Settings({
	opened,
	language,
	t,
	version,
	board,
	settings,
	boardPackages,
	onBoardPackagesChanged,
	hasHost,
	onLanguage,
	onSettings,
	update,
	onUpdate,
	installing,
	installError,
	onInstall,
	onClose,
	onError,
}: SettingsProps) {
	const [check, setCheck] = useState<Check>({ kind: "idle" });
	const windows = platform(navigator.userAgent) === "windows";
	// The release found by "Check now", else the one already found: no need to check again.
	const found = check.kind === "found" ? check.release : check.kind === "idle" ? update : null;

	const checkNow = async () => {
		setCheck({ kind: "checking" });
		try {
			const release = await findUpdate(version);
			if (release) {
				setCheck({ kind: "found", release });
				onUpdate(release);
			} else {
				setCheck({ kind: "up_to_date" });
			}
		} catch {
			setCheck({ kind: "failed" });
		}
	};

	return (
		<Modal opened={opened} onClose={onClose} title={t("settings.title")} centered>
			<Stack gap="lg">
				<Stack gap={6}>
					<Title order={6}>{t("language.label")}</Title>
					<SegmentedControl
						aria-label={t("language.label")}
						data={[
							{ value: "fr", label: "Français" },
							{ value: "en", label: "English" },
						]}
						value={language}
						onChange={(value) => onLanguage(value as Language)}
					/>
				</Stack>
				<Stack gap={6}>
					<Title order={6}>{t("settings.theme")}</Title>
					<SegmentedControl
						aria-label={t("settings.theme")}
						data={[
							{ value: "", label: t("settings.theme_system") },
							{ value: "light", label: t("settings.theme_light") },
							{ value: "dark", label: t("settings.theme_dark") },
						]}
						value={settings.theme}
						onChange={(value) => onSettings({ ...settings, theme: value as SavedSettings["theme"] })}
					/>
				</Stack>
				<Stack gap={6}>
					<Title order={6}>{t("settings.updates")}</Title>
					{version && <Text size="sm">{t("settings.version", { version })}</Text>}
					<Group gap="sm">
						<Button variant="light" loading={check.kind === "checking"} disabled={!version} onClick={() => void checkNow()}>
							{t("settings.check_now")}
						</Button>
						{check.kind === "up_to_date" && (
							<Text size="sm" c="green">
								{t("settings.up_to_date")}
							</Text>
						)}
						{check.kind === "failed" && (
							<Text size="sm" c="orange">
								{t("settings.check_failed")}
							</Text>
						)}
						{found && (
							<Text size="sm" c="blue">
								{t("update.available", { version: found.version, current: version })}
							</Text>
						)}
					</Group>
					{found && (
						<Stack gap={6}>
							<Group gap="sm">
								{windows && found.download.endsWith(".exe") && (
									<Button loading={installing} onClick={() => onInstall(found)}>
										{t("settings.install_update")}
									</Button>
								)}
								{!windows && found.download.endsWith(".dmg") && (
									<Button onClick={() => void bridge.openPage(found.download, t("status.browser_failed")).catch(onError)}>
										{t("update.download")}
									</Button>
								)}
								<Button variant="default" onClick={() => void bridge.openPage(found.page, t("status.browser_failed")).catch(onError)}>
									{t("update.notes")}
								</Button>
							</Group>
							<Text size="xs" c="dimmed">
								{t(windows ? "settings.install_help" : "settings.install_help_source")}
							</Text>
							{!windows && <Code block>{"git pull\n./Scratch2Arduino_installer.sh"}</Code>}
							{installing && <Text size="sm">{t("settings.downloading")}</Text>}
							{installError && (
								<Text size="sm" c="red">
									{installError}
								</Text>
							)}
						</Stack>
					)}
					<Checkbox
						label={t("settings.check_at_start")}
						checked={settings.checkUpdates}
						onChange={(event) => onSettings({ ...settings, checkUpdates: event.currentTarget.checked })}
					/>
				</Stack>
				{hasHost && (
					<Stack gap={6}>
						<Title order={6}>{t("packages.title")}</Title>
						<Text size="sm">{t("packages.help")}</Text>
						<BoardPackageList language={language} t={t} packages={boardPackages} onChanged={onBoardPackagesChanged} />
					</Stack>
				)}
				<Stack gap={6}>
					<Title order={6}>{t("settings.help")}</Title>
					<Text size="sm">{t("settings.report_help")}</Text>
					<Group gap="sm">
						<Button
							variant="default"
							onClick={() => void bridge.openPage(reportUrl({ version, board }, navigator.userAgent), t("status.browser_failed")).catch(onError)}
						>
							{t("settings.report")}
						</Button>
					</Group>
				</Stack>
			</Stack>
		</Modal>
	);
}
