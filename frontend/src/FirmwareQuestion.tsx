import { Alert, Button, Group, Text } from "@mantine/core";

import type { MessageKey } from "@/i18n";

interface FirmwareQuestionProps {
	/** Why the Live program is needed, from the host (already in the user's language). */
	message: string;
	t(key: MessageKey, params?: Record<string, string>): string;
	onSend(): void;
	onCancel(): void;
}

/**
 * The question asked in a setup window before the Live program replaces the board's program
 * (issue #306, as for the Live mode in #181): nothing is sent until the user agrees.
 */
export function FirmwareQuestion({ message, t, onSend, onCancel }: FirmwareQuestionProps) {
	return (
		<Alert color="yellow" variant="light" title={t("live.firmware_title")}>
			<Text size="sm" mb="sm">
				{message}
			</Text>
			<Group justify="flex-end" gap="xs">
				<Button variant="default" size="xs" onClick={onCancel}>
					{t("dialog.cancel")}
				</Button>
				<Button size="xs" onClick={onSend}>
					{t("setup.firmware_send")}
				</Button>
			</Group>
		</Alert>
	);
}
