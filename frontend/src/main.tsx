import "@mantine/core/styles.css";
import "@/theme/fonts.css";
import "@/theme/syntax.css";
import "@/theme/brand.css";

import { MantineProvider } from "@mantine/core";
import { StrictMode } from "react";
import { createRoot } from "react-dom/client";

import { App } from "@/App";
import { ErrorBoundary } from "@/ErrorBoundary";
import { installNavigationGuard } from "@/navigationGuard";
import { cssVariablesResolver, theme } from "@/theme/theme";

const root = document.getElementById("root");
if (!root) throw new Error("index.html has no #root element");

installNavigationGuard();

/** Blockly measures the texts of the blocks once: their font must be ready before the first one. */
const BLOCK_FONT = 'bold 16px "Onest"';

const application = (
	<StrictMode>
		<MantineProvider theme={theme} cssVariablesResolver={cssVariablesResolver} defaultColorScheme="auto">
			<ErrorBoundary>{(attempt) => <App key={attempt} />}</ErrorBoundary>
		</MantineProvider>
	</StrictMode>
);
const start = () => createRoot(root).render(application);
// Without the font, the application starts all the same, with the one of the system.
document.fonts.load(BLOCK_FONT).then(start, start);
