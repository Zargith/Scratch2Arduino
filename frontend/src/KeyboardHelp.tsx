// The keys of the block area (audit #324), opened with "/" from the blocks: the blocks can be read,
// moved and edited without a mouse (@blockly/keyboard-navigation).
import { Kbd, Modal, Table } from "@mantine/core";

import type { MessageKey } from "@/i18n";

/** Each row: the keys (a message when their names depend on the language), then what they do. */
const rows: readonly (readonly [string | { name: MessageKey }, MessageKey])[] = [
	["Tab", "keys.reach"],
	[{ name: "keys.arrows_name" }, "keys.arrows"],
	["N / B", "keys.stacks"],
	[{ name: "keys.enter_name" }, "keys.enter"],
	["T", "keys.palette"],
	["M", "keys.move"],
	[{ name: "keys.delete_name" }, "keys.delete"],
	["X", "keys.disconnect"],
	["Ctrl+C / Ctrl+V", "keys.copy"],
	["Ctrl+Z / Ctrl+Y", "keys.undo"],
	[{ name: "keys.escape_name" }, "keys.escape"],
	["/", "keys.help"],
];

interface KeyboardHelpProps {
	opened: boolean;
	t: (key: MessageKey) => string;
	onClose: () => void;
}

export function KeyboardHelp({ opened, t, onClose }: KeyboardHelpProps) {
	return (
		<Modal opened={opened} onClose={onClose} title={t("keys.title")} closeButtonProps={{ "aria-label": t("status.close") }} centered>
			<Table>
				<Table.Tbody>
					{rows.map(([keys, action]) => (
						<Table.Tr key={action}>
							<Table.Td style={{ whiteSpace: "nowrap" }}>
								<Kbd>{typeof keys === "string" ? keys : t(keys.name)}</Kbd>
							</Table.Td>
							<Table.Td>{t(action)}</Table.Td>
						</Table.Tr>
					))}
				</Table.Tbody>
			</Table>
		</Modal>
	);
}
