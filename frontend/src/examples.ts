// Example projects shipped inside the editor (examples/projects): the project, its wiring
// diagram and a short text in both languages. Vite bundles them, so the gallery works
// offline and without the native host.
import type { Language } from "@/catalog";
import type { Project, ProjectBlock } from "@/project/convert";

import gallery from "../../examples/projects/gallery.json";

type Texts = Record<Language, string>;

export interface Example {
	/** Folder of the project (the variant's own folder for an example with variants). */
	id: string;
	/** Id of the gallery entry: the variants of one example share it. */
	group: string;
	/** Name of the variant (which parts it uses), for an example with variants. */
	variant?: Texts;
	title: Texts;
	description: Texts;
	parts: Texts;
	project: Project;
	/** URL of the wiring diagram (inlined into the page when built). */
	wiring: string;
}

const projects = import.meta.glob<Project>("../../examples/projects/*/project.json", { eager: true, import: "default" });
const diagrams = import.meta.glob<string>("../../examples/projects/*/wiring.png", { eager: true, import: "default" });

const folder = (id: string) => `../../examples/projects/${id}`;

interface GalleryVariant {
	id: string;
	label: Texts;
	parts?: Texts;
	/** What this variant does differently (a level: "advanced", with "My code"...). */
	description?: Texts;
}

interface GalleryEntry {
	id: string;
	title: Texts;
	description: Texts;
	parts: Texts;
	variants?: GalleryVariant[];
}

/**
 * The examples of gallery.json that have both a project and a diagram, in the learner order. An
 * example with variants (same program, other parts) gives one Example per variant.
 */
export const examples: Example[] = (gallery.examples as GalleryEntry[]).flatMap(({ variants, ...entry }) =>
	(variants ?? [{ id: entry.id }]).flatMap((variant: Partial<GalleryVariant> & { id: string }) => {
		const project = projects[`${folder(variant.id)}/project.json`];
		// A variant with the same parts (another level of the program) shows the example's diagram.
		const wiring = diagrams[`${folder(variant.id)}/wiring.png`] ?? diagrams[`${folder(entry.id)}/wiring.png`];
		if (!project || !wiring) return [];
		return [
			{
				...entry,
				id: variant.id,
				group: entry.id,
				...(variant.label ? { variant: variant.label } : {}),
				parts: variant.parts ?? entry.parts,
				description: variant.description ?? entry.description,
				project,
				wiring,
			},
		];
	})
);

/** The examples grouped as the gallery shows them: one card per entry, its variants inside. */
export const exampleGroups: Example[][] = examples.reduce<Example[][]>((groups, example) => {
	const last = groups[groups.length - 1];
	if (last?.[0]?.group === example.group) last.push(example);
	else groups.push([example]);
	return groups;
}, []);

/**
 * The English version of an example (examples/projects/<id>/en.json): the projects are written in
 * French, this gives what an English user should see instead (#210).
 */
export interface ExampleTranslation {
	/** Names of variables, functions, function inputs and My code functions or variables. */
	names?: Record<string, string>;
	/** Texts typed in blocks: what the screen shows, the words the phone sends... */
	texts?: Record<string, string>;
	/** The whole My code file, in English (the names it holds match `names`). */
	code?: string;
}

const translationFiles = import.meta.glob<ExampleTranslation>("../../examples/projects/*/en.json", { eager: true, import: "default" });

/** English versions of the examples, by example id (examples without French words have none). */
export const exampleTranslations: Readonly<Partial<Record<string, ExampleTranslation>>> = Object.fromEntries(
	Object.entries(translationFiles).map(([path, translation]) => [path.split("/").at(-2) ?? "", translation])
);

/** The translation of `value` in `table`, or `value` itself (own keys only: no "constructor"...). */
const lookup = (table: Readonly<Record<string, string>>, value: string): string => (Object.hasOwn(table, value) ? (table[value] ?? value) : value);

/** Blocks whose NAME field holds a name: a function input, a My code function or variable. */
const namedBlock = (type: string): boolean => type === "functions_parameter" || type.startsWith("mycode_");

function translateBlock(block: ProjectBlock, names: Record<string, string>, texts: Record<string, string>): ProjectBlock {
	const renames = namedBlock(block.type);
	return {
		...block,
		...(block.fields
			? { fields: Object.fromEntries(Object.entries(block.fields).map(([key, value]) => [key, renames && key === "NAME" ? lookup(names, value) : value])) }
			: {}),
		...(block.inputs
			? {
					inputs: Object.fromEntries(
						Object.entries(block.inputs).map(([key, input]) => [
							key,
							{
								...input,
								...(input.value !== undefined ? { value: lookup(texts, input.value) } : {}),
								...(input.block ? { block: translateBlock(input.block, names, texts) } : {}),
							},
						])
					),
				}
			: {}),
		...(block.statements
			? { statements: Object.fromEntries(Object.entries(block.statements).map(([key, stack]) => [key, stack.map((inner) => translateBlock(inner, names, texts))])) }
			: {}),
	};
}

/** The project with the names, texts and My code of `translation`. */
function translateProject(project: Project, translation: ExampleTranslation): Project {
	const names = translation.names ?? {};
	const texts = translation.texts ?? {};
	const rename = (name: string) => lookup(names, name);
	return {
		...project,
		variables: project.variables.map((variable) => ({ ...variable, name: rename(variable.name) })),
		...(project.functions
			? { functions: project.functions.map((fn) => ({ ...fn, name: rename(fn.name), ...(fn.parameters ? { parameters: fn.parameters.map(rename) } : {}) })) }
			: {}),
		scripts: project.scripts.map((script) => ({ ...script, blocks: script.blocks.map((block) => translateBlock(block, names, texts)) })),
		...(project.userCode && translation.code !== undefined ? { userCode: { ...project.userCode, code: translation.code } } : {}),
	};
}

/** A copy of the example's project in the user's language (names, texts and My code). */
export function exampleProject(example: Example, language: Language): Project {
	const project = structuredClone(example.project);
	const translation = language === "en" ? exampleTranslations[example.id] : undefined;
	return { ...(translation ? translateProject(project, translation) : project), name: example.title[language] };
}
