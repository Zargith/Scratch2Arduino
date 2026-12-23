// Names on hover for the buttons Mantine draws itself: the close crosses of the windows and
// messages, and the eye of a password field.
import { MantineThemeProvider } from "@mantine/core";
import type { ReactNode } from "react";

import type { MessageKey } from "@/i18n";

export function HoverNames({ t, children }: { t: (key: MessageKey) => string; children: ReactNode }) {
	const named = (key: MessageKey) => ({ title: t(key), "aria-label": t(key) });
	const theme = {
		components: {
			CloseButton: { defaultProps: named("close") },
			PasswordInput: { defaultProps: { visibilityToggleButtonProps: named("password.toggle") } },
		},
	};
	return <MantineThemeProvider theme={theme}>{children}</MantineThemeProvider>;
}
