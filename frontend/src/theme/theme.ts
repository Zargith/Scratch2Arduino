// Mantine theme of Emboîte. The fonts are in theme/fonts (the application runs offline).
import {
	Badge,
	createTheme,
	defaultVariantColorsResolver,
	v8CssVariablesResolver,
	virtualColor,
	type CSSVariablesResolver,
	type VariantColorsResolver,
} from "@mantine/core";

import { brandRamps, colourUses } from "@/theme/colors";

const { "primary-light": primaryLight, "primary-dark": primaryDark, ...ramps } = brandRamps;

/** Text on a filled brand colour: chosen for each appearance (colourUses), not guessed from its lightness. */
const variantColorResolver: VariantColorsResolver = (input) => {
	const resolved = defaultVariantColorsResolver(input);
	const color = input.color ?? input.theme.primaryColor;
	return input.variant === "filled" && color in colourUses.light
		? { ...resolved, color: `var(--mantine-color-${color}-contrast)` }
		: resolved;
};

export const theme = createTheme({
	colors: {
		"primary-light": primaryLight,
		"primary-dark": primaryDark,
		...ramps,
		blue: virtualColor({ name: "blue", light: "primary-light", dark: "primary-dark" }),
	},
	primaryColor: "blue",
	primaryShade: { light: 6, dark: 6 },
	defaultRadius: "md",
	radius: { xs: "3px", sm: "5px", md: "7px", lg: "9px", xl: "18px" },
	fontFamily: "'Onest', sans-serif",
	fontFamilyMonospace: "'Cascadia Mono', monospace",
	headings: { fontFamily: "'Onest', sans-serif", fontWeight: "800" },
	autoContrast: true,
	variantColorResolver,
	// Mantine modals, menus, loaders and alerts stop animating with prefers-reduced-motion (audit #325).
	respectReducedMotion: true,
	// The smallest text (size="xs": hints, labels, panel lines) is 14px, as the rest: 12px was too
	// small for children of 8 to 14 (audit #211). Hierarchy comes from colour and weight instead.
	fontSizes: { xs: "0.875rem" },
	components: {
		// Badges have their own scale (9 to 11 px, capitals) that ignores fontSizes: same 14 px instead.
		Badge: Badge.extend({
			defaultProps: { size: "lg", tt: "none" },
			vars: () => ({ root: { "--badge-fz": "var(--mantine-font-size-sm)" } }),
		}),
	},
});

const colourVariables = (scheme: "light" | "dark"): Record<string, string> => ({
	// Links: Mantine would take the pale fill, unreadable on white.
	"--mantine-color-anchor": colourUses[scheme].blue.text,
	...Object.fromEntries(
		Object.entries(colourUses[scheme]).flatMap(([name, use]) => [
			[`--mantine-color-${name}-filled`, use.filled],
			[`--mantine-color-${name}-filled-hover`, use.hover],
			[`--mantine-color-${name}-contrast`, use.contrast],
			[`--mantine-color-${name}-light`, use.light],
			[`--mantine-color-${name}-light-hover`, use.lightHover],
			[`--mantine-color-${name}-light-color`, use.text],
			[`--mantine-color-${name}-text`, use.text],
			[`--mantine-color-${name}-outline`, use.text],
		])
	),
});

/** The surfaces are the brand's own (theme/brand.css), in both appearances. */
const surfaceVariables = {
	"--mantine-color-body": "var(--brand-surface)",
	"--mantine-color-text": "var(--brand-text)",
	"--mantine-color-dimmed": "var(--brand-muted)",
	"--mantine-color-placeholder": "var(--brand-muted)",
	"--mantine-color-default": "var(--brand-surface)",
	"--mantine-color-default-hover": "var(--brand-sunken)",
	"--mantine-color-default-color": "var(--brand-text)",
	"--mantine-color-default-border": "var(--brand-border)",
};

export const cssVariablesResolver: CSSVariablesResolver = (resolvedTheme) => {
	const resolved = v8CssVariablesResolver(resolvedTheme);
	return {
		variables: resolved.variables,
		light: { ...resolved.light, ...surfaceVariables, ...colourVariables("light") },
		dark: { ...resolved.dark, ...surfaceVariables, ...colourVariables("dark") },
	};
};
