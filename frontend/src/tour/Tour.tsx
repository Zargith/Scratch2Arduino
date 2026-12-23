// Card of the interactive tutorial: the current step, a ring around what to use, and the Next
// button that turns on once the step sees that it is done.
import { ActionIcon, Badge, Button, Group, Paper, Progress, Stack, Text, Title, VisuallyHidden, Tooltip } from "@mantine/core";
import { IconCheck, IconChevronDown, IconChevronUp, IconLock, IconX } from "@tabler/icons-react";
import { useEffect, useRef, useState } from "react";

import { catalog, type Language } from "@/catalog";
import { translate, type MessageKey } from "@/i18n";
import { steps, type TourContext, type TourStep, type TourTarget } from "@/tour/steps";
import "@/tour/Tour.css";

interface TourProps {
	language: Language;
	context: TourContext;
	/** Index of the step shown. */
	step: number;
	onStep(step: number): void;
	/** The card's button of a step (writing the tune in "My code"). */
	onAction(action: NonNullable<TourStep["action"]>["run"]): void;
	/** Blocks of the steps already passed are locked (told once in the card). */
	locked?: boolean;
	onClose(): void;
}

/** The element a step points at, if it is on screen. */
export function findTarget(target: TourTarget | undefined, language: Language, root: ParentNode = document): HTMLElement | null {
	if (!target) return null;
	if (target.kind === "label") {
		const label = translate(language, target.key as MessageKey);
		return root.querySelector<HTMLElement>(`[aria-label="${CSS.escape(label)}"]`);
	}
	const text =
		target.kind === "text" ? target.text[language] : (catalog.find((entry) => entry.category.id === target.id)?.category.name[language] ?? "");
	const candidates =
		target.kind === "text"
			? root.querySelectorAll<HTMLElement>("button")
			: root.querySelectorAll<HTMLElement>(".scratchCategoryMenuItem, [role='treeitem']");
	return [...candidates].find((element) => element.textContent?.trim() === text && element.getClientRects().length > 0) ?? null;
}

/** Position of the ring around the target, followed while the window changes. */
function useRing(target: TourTarget | undefined, language: Language): DOMRect | null {
	const [rect, setRect] = useState<DOMRect | null>(null);
	useEffect(() => {
		const update = () => {
			const found = findTarget(target, language)?.getBoundingClientRect() ?? null;
			setRect((current) =>
				current && found && current.x === found.x && current.y === found.y && current.width === found.width && current.height === found.height
					? current
					: found
			);
		};
		update();
		const timer = window.setInterval(update, 400);
		return () => window.clearInterval(timer);
	}, [target, language]);
	return rect;
}

export function Tour({ language, context, step, onStep, onAction, locked = false, onClose }: TourProps) {
	const t = (key: MessageKey, params?: Record<string, string>) => translate(language, key, params);
	const current = steps[Math.min(step, steps.length - 1)]!;
	const [folded, setFolded] = useState(false);
	/**
	 * What the step saw since it started, and the editor when it started. State, not refs written
	 * while rendering: a render that React drops (StrictMode renders twice) must not leave memory
	 * behind that makes a step look done before the child did it (audit #321).
	 */
	const [seen, setSeen] = useState<{ step: number; memory: Record<string, unknown>; start: TourContext }>({
		step,
		memory: {},
		start: context,
	});
	const sameStep = seen.step === step;
	if (!sameStep) setSeen({ step, memory: {}, start: context });
	const memory = sameStep ? seen.memory : {};
	const start = sameStep ? seen.start : context;
	// A step writes what it saw into the memory it is given: it gets a copy, kept by the effect below.
	const noted = { ...memory };
	const done = current.done(context, noted, start);
	const notedText = JSON.stringify(noted);
	useEffect(() => {
		setSeen((previous) =>
			previous.step === step && JSON.stringify(previous.memory) !== notedText
				? { ...previous, memory: JSON.parse(notedText) as Record<string, unknown> }
				: previous
		);
	}, [notedText, step]);
	const ring = useRing(folded ? undefined : current.target, language);
	const last = step >= steps.length - 1;
	const showDone = done && step > 0 && !last;
	const card = useRef<HTMLDivElement>(null);
	const title = useRef<HTMLHeadingElement>(null);
	/** Focus was in the card when the step changed (Next, Back): it goes to the new step's title (audit #211). */
	const focusInCard = useRef(false);
	useEffect(() => {
		if (focusInCard.current) title.current?.focus();
		focusInCard.current = false;
	}, [step]);
	const changeStep = (next: number) => {
		focusInCard.current = card.current?.contains(document.activeElement) ?? false;
		onStep(next);
	};

	return (
		<>
			{ring && <div className="s2a-tour-ring" style={{ left: ring.left - 6, top: ring.top - 6, width: ring.width + 12, height: ring.height + 12 }} />}
			<Paper
				ref={card}
				className="s2a-tour-card"
				shadow="lg"
				radius="md"
				p="md"
				withBorder
				role="dialog"
				aria-label={t("tour.title")}
				onKeyDown={(event) => {
					// Escape folds the card (quitting would lose the tutorial's progress).
					if (event.key === "Escape" && !folded) {
						event.stopPropagation();
						setFolded(true);
					}
				}}
			>
				{/* Read out when the step changes, and apart when it is done: the card is not where the child works. */}
				<VisuallyHidden role="status" aria-live="polite">
					{`${t("tour.progress", { step: String(step + 1), total: String(steps.length) })}: ${current.title[language]}.`}
				</VisuallyHidden>
				<VisuallyHidden role="status" aria-live="polite">
					{showDone ? t("tour.step_done") : ""}
				</VisuallyHidden>
				<Stack gap="xs">
					<Group justify="space-between" wrap="nowrap" gap="xs">
						<Badge variant="light">{t("tour.progress", { step: String(step + 1), total: String(steps.length) })}</Badge>
						<Group gap={4} wrap="nowrap">
							<Tooltip label={t(folded ? "tour.unfold" : "tour.fold")}>
								<ActionIcon variant="subtle" aria-label={t(folded ? "tour.unfold" : "tour.fold")} onClick={() => setFolded(!folded)}>
									{folded ? <IconChevronUp size={16} /> : <IconChevronDown size={16} />}
								</ActionIcon>
							</Tooltip>
							<Tooltip label={t("tour.close")}>
								<ActionIcon variant="subtle" aria-label={t("tour.close")} onClick={onClose}>
									<IconX size={16} />
								</ActionIcon>
							</Tooltip>
						</Group>
					</Group>
					<Progress value={((step + (done ? 1 : 0)) * 100) / steps.length} size="xs" />
					<Title order={5} ref={title} tabIndex={-1}>
						{current.title[language]}
					</Title>
					{!folded && (
						<>
							<Text size="sm">{current.text[language]}</Text>
							{current.action && (
								<Button variant="light" onClick={() => onAction(current.action!.run)} style={{ alignSelf: "flex-start" }}>
									{current.action.label[language]}
								</Button>
							)}
							{locked && !last && (
								<Text size="xs" c="dimmed">
									<IconLock size={12} style={{ verticalAlign: "middle" }} /> {t("tour.locked")}
								</Text>
							)}
							{showDone && (
								<Text size="sm" c="green" fw={500}>
									<IconCheck size={14} style={{ verticalAlign: "middle" }} /> {t("tour.step_done")}
								</Text>
							)}
						</>
					)}
					<Group justify="space-between">
						<Button variant="default" size="xs" disabled={step === 0} onClick={() => changeStep(step - 1)}>
							{t("tour.back")}
						</Button>
						{last ? (
							<Button size="xs" onClick={onClose}>
								{t("tour.finish")}
							</Button>
						) : (
							<Button size="xs" disabled={!done} onClick={() => changeStep(step + 1)}>
								{t("tour.next")}
							</Button>
						)}
					</Group>
				</Stack>
			</Paper>
		</>
	);
}
