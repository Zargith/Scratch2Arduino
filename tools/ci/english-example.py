"""Write the English version of an example project, as the editor opens it in English (#210).

Usage: python3 -I tools/ci/english-example.py <examples/projects/<id>> <output project.json>

Applies <id>/en.json to <id>/project.json with the same rules as frontend/src/examples.ts
(exampleProject): `names` renames variables, functions, function inputs and the NAME field of
blocks; `texts` replaces the texts typed in block inputs; `code` replaces the My code file. The CI
compiles the result, so that the English My code is checked like the French one.
"""
import json
import sys
from pathlib import Path


def named_block(block_type):
    """Blocks whose NAME field holds a name: a function input, a My code function or variable."""
    return block_type == "functions_parameter" or block_type.startswith("mycode_")


def translate_block(block, names, texts):
    for key, value in block.get("fields", {}).items():
        if key == "NAME" and named_block(block.get("type", "")):
            block["fields"][key] = names.get(value, value)
    for item in block.get("inputs", {}).values():
        if "value" in item:
            item["value"] = texts.get(item["value"], item["value"])
        if "block" in item:
            translate_block(item["block"], names, texts)
    for stack in block.get("statements", {}).values():
        for inner in stack:
            translate_block(inner, names, texts)


def main():
    folder, output = Path(sys.argv[1]), Path(sys.argv[2])
    project = json.loads((folder / "project.json").read_text(encoding="utf-8"))
    english = json.loads((folder / "en.json").read_text(encoding="utf-8"))
    names, texts = english.get("names", {}), english.get("texts", {})
    for variable in project.get("variables", []):
        variable["name"] = names.get(variable["name"], variable["name"])
    for function in project.get("functions", []):
        function["name"] = names.get(function["name"], function["name"])
        if "parameters" in function:
            function["parameters"] = [names.get(name, name) for name in function["parameters"]]
    for script in project.get("scripts", []):
        for block in script.get("blocks", []):
            translate_block(block, names, texts)
    if "code" in english and "userCode" in project:
        project["userCode"]["code"] = english["code"]
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(project, ensure_ascii=False, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
