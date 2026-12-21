// scratch-blocks ships its own copy of Blockly inside its bundle. Plugins that import "blockly" or
// "blockly/core" (@blockly/keyboard-navigation) are pointed here (vite.config.ts) so that they use
// that same copy: a second Blockly would have its own shortcuts and focus, and do nothing.
import { Msg } from "scratch-blocks";

export * from "scratch-blocks";

// Key names the keyboard navigation reads once, when it loads (the scratch-blocks messages have
// none): the same in French and English.
const keyNames: Record<string, string> = {
	CONTROL_KEY: "Ctrl",
	ALT_KEY: "Alt",
	COMMAND_KEY: "Cmd",
	OPTION_KEY: "Option",
	WINDOWS: "Windows",
	MAC_OS: "macOS",
	LINUX: "Linux",
	CHROME_OS: "ChromeOS",
	UNKNOWN: "",
};
for (const [key, name] of Object.entries(keyNames)) Msg[key] ??= name;
