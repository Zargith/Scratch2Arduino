import { AppShell, type AppShellProps } from "@mantine/core";
import type { CSSProperties, ReactNode } from "react";

import "@/Shell.css";
import { LogoMark, Wordmark } from "@/theme/Logo";

/** The commands of the window, made by App.tsx. A falsy one is not shown (Wi-Fi on a board without it...). */
export interface ShellSlots {
	name: ReactNode;
	newProject: ReactNode;
	open: ReactNode;
	recent: ReactNode;
	save: ReactNode;
	view: ReactNode;
	board: ReactNode;
	port: ReactNode;
	refresh: ReactNode;
	tutorials: ReactNode;
	libraries: ReactNode;
	monitor: ReactNode;
	wifi: ReactNode;
	bluetooth: ReactNode;
	wiring: ReactNode;
	help: ReactNode;
	live: ReactNode;
	steps: ReactNode;
	build: ReactNode;
	upload: ReactNode;
	settings: ReactNode;
}

interface ShellProps {
	slots: ShellSlots;
	/** Accessible name of the toolbar. */
	label: string;
	/** Name of the application. */
	title: string;
}

/** Room taken by the bars around the work area (px). */
export const shellInsets = { top: 122, right: 0, bottom: 0, left: 0 } as const;

/** Window width (px) above which Live, Check and Upload show their name beside their icon. */
export const labelsAbove = 1200;

export const shellProps: Pick<AppShellProps, "header" | "navbar" | "aside" | "footer"> = {
	header: { height: shellInsets.top },
};

/** The same room for the style sheets and the panels: var(--shell-top)... */
export const shellVariables = {
	"--shell-top": `${shellInsets.top}px`,
	"--shell-right": `${shellInsets.right}px`,
	"--shell-bottom": `${shellInsets.bottom}px`,
	"--shell-left": `${shellInsets.left}px`,
} as CSSProperties;

/** Two rows: the project and the tools above, the view, the board and the run below. */
export function Shell({ slots, label, title }: ShellProps) {
	return (
		<AppShell.Header className="shell-stack" role="toolbar" aria-label={label}>
			<div className="shell-bar shell-menu">
				<LogoMark size={48} title={title} />
				<Wordmark height={25} />
				<span className="shell-space" />
				<div className="shell-group shell-file">
					{slots.newProject}
					{slots.open}
					{slots.recent}
					{slots.save}
				</div>
				{slots.name}
				<span className="shell-space" />
				<div className="shell-group shell-tools">
					{slots.tutorials}
					{slots.libraries}
					{slots.monitor}
					{slots.wifi}
					{slots.bluetooth}
					{slots.wiring}
					{slots.help}
					{slots.settings}
				</div>
			</div>
			<div className="shell-bar shell-work">
				<div className="shell-group shell-view">{slots.view}</div>
				<div className="shell-group shell-target">
					{slots.board}
					{slots.port}
					{slots.refresh}
				</div>
				<span className="shell-space" />
				<div className="shell-group shell-run">
					{slots.live}
					{slots.steps}
					{slots.build}
					{slots.upload}
				</div>
			</div>
		</AppShell.Header>
	);
}
