// Palette of Emboîte. The names are the ones the application already uses (color="green"...).
import type { MantineColorsTuple } from "@mantine/core";

/** Ten shades of each colour, the brand's own value at index 6. */
// prettier-ignore
export const brandRamps = {
	/** Main colour in the light appearance... */
	"primary-light": ["#f2f6fb", "#e3f1ff", "#d5e9ff", "#c6e2fe", "#b7d9fd", "#a8d1fb", "#99c8f8", "#80acd9", "#6992bb", "#52789e"],
	/** ...and in the dark one. */
	"primary-dark":  ["#f2f6fb", "#e3f1ff", "#d5e9ff", "#c6e2fe", "#b7d9fd", "#a8d1fb", "#99c8f8", "#80acd9", "#6992bb", "#52789e"],
	/** Check, success. */
	"green":         ["#f1f8f3", "#e3f6ea", "#d5f2e0", "#c7eed5", "#b8e9cb", "#a9e4c1", "#9adfb6", "#80c19b", "#67a581", "#4f8968"],
	/** Upload, warnings and errors. */
	"orange":        ["#fcf4f0", "#feece1", "#fde3d3", "#fedac3", "#fecfb3", "#ffc4a0", "#ffb98c", "#df9e74", "#c0845c", "#a26a45"],
	/** Live mode is running. */
	"pink":          ["#fbf3f6", "#fee9f1", "#ffdfeb", "#fed4e4", "#fdc9dd", "#fbbdd6", "#f8b2cf", "#d997b3", "#ba7e97", "#9d657d"],
	/** Surfaces of the dark appearance, from the text to the deepest background. */
	"dark":          ["#eef1f7", "#d1d8e4", "#b4bfd2", "#828ea3", "#505c74", "#444f65", "#374155", "#2d3546", "#252c3a", "#1a1f29"],
	/** Neutrals of the light appearance. */
	"gray":          ["#fbfdff", "#ebf3fc", "#e1ecf7", "#d7e4f1", "#b7c4d4", "#8a97ab", "#56637c", "#45516b", "#333f59", "#24304a"],
} as const satisfies Record<string, MantineColorsTuple>;

interface ColourUse {
	filled: string;
	hover: string;
	/** Text on the filled colour. */
	contrast: string;
	light: string;
	lightHover: string;
	/** Text on `light`, and coloured text: 4.5:1 at least (WCAG 1.4.3). */
	text: string;
}

type Hue = "blue" | "green" | "orange" | "pink";

export const colourUses: Record<"light" | "dark", Record<Hue, ColourUse>> = {
	light: {
		blue: { filled: "#99c8f8", hover: "#80acd9", contrast: "#24304a", light: "#f3f8fe", lightHover: "#ebf4fe", text: "#4b6e91" },
		green: { filled: "#9adfb6", hover: "#80c19b", contrast: "#24304a", light: "#f3fbf6", lightHover: "#ebf9f0", text: "#437458" },
		orange: { filled: "#ffb98c", hover: "#df9e74", contrast: "#24304a", light: "#fff7f1", lightHover: "#fff1e8", text: "#95623f" },
		pink: { filled: "#f8b2cf", hover: "#d997b3", contrast: "#24304a", light: "#fef6f9", lightHover: "#fef0f5", text: "#905d73" },
	},
	dark: {
		blue: { filled: "#99c8f8", hover: "#80acd9", contrast: "#24304a", light: "#43526a", lightHover: "#4d617b", text: "#99c8f8" },
		green: { filled: "#9adfb6", hover: "#80c19b", contrast: "#24304a", light: "#43575c", lightHover: "#4e6868", text: "#9adfb6" },
		orange: { filled: "#ffb98c", hover: "#df9e74", contrast: "#24304a", light: "#574f54", lightHover: "#6c5d5b", text: "#ffb98c" },
		pink: { filled: "#f8b2cf", hover: "#d997b3", contrast: "#24304a", light: "#564e61", lightHover: "#6a5a6f", text: "#f8b2cf" },
	},
};
