import { readdirSync } from "node:fs";
import { resolve } from "node:path";

import { describe, expect, it } from "vitest";

import { exampleGroups, exampleProject, examples, exampleTranslations } from "@/examples";
import { projectToWorkspace, unknownBlockTypes, type Project, type ProjectBlock } from "@/project/convert";

const projectsDir = resolve(__dirname, "../../examples/projects");

describe("example gallery", () => {
	it("lists every example folder except the all-blocks test project", () => {
		const folders = readdirSync(projectsDir, { withFileTypes: true })
			.filter((entry) => entry.isDirectory() && entry.name !== "all-blocks")
			.map((entry) => entry.name)
			.sort();
		expect(examples.map((example) => example.id).sort()).toEqual(folders);
	});

	it("only holds blocks the editor knows", () => {
		for (const example of examples) {
			expect(unknownBlockTypes(example.project), example.id).toEqual([]);
			expect(() => projectToWorkspace(example.project)).not.toThrow();
		}
	});

	it("names the project in the user's language without changing the example", () => {
		const blink = examples.find((example) => example.id === "blink");
		expect(blink).toBeDefined();
		if (!blink) return;
		const before = blink.project.name;
		expect(exampleProject(blink, "en").name).toBe("Blink");
		expect(exampleProject(blink, "fr").name).toBe("Clignotant");
		expect(blink.project.name).toBe(before);
		expect(blink.wiring).not.toBe("");
	});

	it("groups the variants of an example in one card", () => {
		const thermometer = exampleGroups.find((group) => group[0]?.group === "thermometer");
		expect(thermometer?.map((example) => example.id)).toEqual(["thermometer", "thermometer-lcd16", "thermometer-advanced"]);
		const [i2c, parallel] = thermometer ?? [];
		expect(i2c?.variant?.fr).toBe("Écran I2C (4 broches)");
		expect(parallel?.parts.en).toContain("16 pins");
		expect(parallel?.wiring).not.toBe(i2c?.wiring);
		const wireless = exampleGroups.find((group) => group[0]?.group === "wireless-station");
		expect(wireless?.map((example) => example.variant?.en)).toEqual(["Over Wi-Fi", "Over Bluetooth"]);
		expect(wireless?.every((example) => example.project.board === "esp32")).toBe(true);
		expect(exampleGroups.flat()).toEqual(examples);
		expect(exampleGroups.filter((group) => group.length === 1).every((group) => group[0]?.variant === undefined)).toBe(true);
	});
	it("offers a novice (blocks) and an advanced (My code) level of some examples", () => {
		const advanced = examples.filter((example) => example.id.endsWith("-advanced"));
		expect(advanced.map((example) => example.group).sort()).toEqual(
			["blink", "button-led", "distance-alarm", "reaction-game", "remote-robot", "servo-potentiometer", "thermometer", "traffic-light"].sort()
		);
		for (const example of advanced) {
			const novice = examples.find((candidate) => candidate.id === example.group);
			expect(novice?.project.userCode, example.group).toBeUndefined();
			expect(example.project.userCode?.code, example.id).toBeTruthy();
			expect(example.project.scripts.flatMap((script) => JSON.stringify(script)).join(""), example.id).toContain("mycode_");
			// Same parts: the advanced level shows the picture of the example.
			expect(example.wiring, example.id).toBe(novice?.wiring);
			expect(example.description.fr, example.id).toMatch(/^Avancé/);
			expect(example.description.en, example.id).toMatch(/^Advanced/);
		}
	});
});

describe("examples in English (#210)", () => {
	const byId = (id: string) => {
		const example = examples.find((candidate) => candidate.id === id);
		if (!example) throw new Error(`no example ${id}`);
		return example;
	};
	const blocksOf = (project: Project): ProjectBlock[] => {
		const all: ProjectBlock[] = [];
		const visit = (block: ProjectBlock) => {
			all.push(block);
			Object.values(block.inputs ?? {}).forEach((input) => input.block && visit(input.block));
			Object.values(block.statements ?? {}).forEach((stack) => stack.forEach(visit));
		};
		project.scripts.forEach((script) => script.blocks.forEach(visit));
		return all;
	};
	const myCodeNames = (project: Project) =>
		blocksOf(project)
			.filter((block) => block.type.startsWith("mycode_"))
			.map((block) => block.fields?.NAME ?? "");
	const textValues = (project: Project) =>
		blocksOf(project).flatMap((block) => Object.values(block.inputs ?? {}).map((input) => input.value ?? ""));
	const accented = /[à-öø-ÿ]/i;
	const escape = (text: string) => text.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");
	const namesOf = (project: Project) => [
		...project.variables.map((variable) => variable.name),
		...(project.functions ?? []).flatMap((fn) => [fn.name, ...(fn.parameters ?? [])]),
		...myCodeNames(project),
	];
	/** Names and texts written the same way in French and English: kept as they are on purpose. */
	const shared = new Set(["", "angle", "distance", "fahrenheit", "flash", "i", "ok", "ok : stop", "Record", "record", "score", "sos", "stop", "temperature", "Temperature (F)"]);

	it("names the functions, variables and texts in English and keeps French in French", () => {
		const robot = byId("remote-robot");
		const english = exampleProject(robot, "en");
		expect(english.functions?.map((fn) => fn.name)).toEqual(["forward", "backward", "turn left", "turn right", "stop"]);
		expect(textValues(english)).toContain("ok : forward");
		expect(textValues(english)).not.toContain("avance");
		const french = exampleProject(robot, "fr");
		expect(french.functions?.[0]?.name).toBe("avancer");
		expect(textValues(french)).toContain("avance");
		expect(robot.project.functions?.[0]?.name).toBe("avancer");
	});

	it("gives My code in English, with the blocks calling its English names", () => {
		const lights = exampleProject(byId("traffic-light-advanced"), "en");
		expect(myCodeNames(lights).sort()).toEqual(["blinkOrange", "lights", "lights"]);
		expect(lights.userCode?.language).toBe("cpp");
		expect(lights.userCode?.code).toContain("void lights(int red, int orange, int green)");
		expect(exampleProject(byId("traffic-light-advanced"), "fr").userCode?.code).toContain("void feux(");
	});

	it("leaves no French name, text or comment in any example opened in English", () => {
		for (const example of examples) {
			const project = exampleProject(example, "en");
			const french = exampleProject(example, "fr");
			// Same blocks in the same order: an English value equal to its French one was not translated.
			const pairs = [...namesOf(project).map((name, index) => [name, namesOf(french)[index]]), ...textValues(project).map((text, index) => [text, textValues(french)[index]])];
			for (const [english, source] of pairs) {
				expect(english, example.id).not.toMatch(accented);
				if (english === source && !/^-?[\d.,]+$/.test(english ?? "")) expect(shared, `${example.id}: "${english}" is not translated`).toContain(english);
			}
			expect(project.userCode?.code ?? "", example.id).not.toMatch(accented);
			expect(project.userCode?.code ?? "", example.id).not.toMatch(/Mon code/);
			// Every My code block still finds its function or variable in the English code.
			for (const name of myCodeNames(project)) expect(project.userCode?.code, `${example.id}: ${name}`).toMatch(new RegExp(`\\b${escape(name)}\\b`));
		}
	});

	it("only translates what the example holds", () => {
		for (const example of examples) {
			const english = exampleTranslations[example.id];
			if (!english) continue;
			const french = example.project;
			const frenchNames = [
				...namesOf(french),
				...blocksOf(french)
					.filter((block) => block.type === "functions_parameter")
					.map((block) => block.fields?.NAME ?? ""),
			];
			for (const name of Object.keys(english.names ?? {})) expect(frenchNames, `${example.id}: ${name}`).toContain(name);
			for (const text of Object.keys(english.texts ?? {})) expect(textValues(french), `${example.id}: ${text}`).toContain(text);
			if (english.code) expect(french.userCode, example.id).toBeDefined();
		}
	});
});
