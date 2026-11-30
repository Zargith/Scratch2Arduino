#!/usr/bin/env python3
"""PreToolUse hook (Bash): blocks `gh pr create` until the review agents
required by the changed files have run in this session.

Rules (see the "Agents et skills" section of CLAUDE.md):
  C++ (core/, apps/, firmware/)         -> ecc:cpp-reviewer
  frontend/ (ts, tsx, js)               -> ecc:typescript-reviewer
  visible texts (resources/i18n/, blocks/, frontend/src/i18n.ts) -> ecc:i18n-sync
  code changed but no doc changed       -> ecc:doc-updater
  PR to main (release)                  -> ecc:security-reviewer only

An agent counts as "run" if the session transcript holds an Agent call with
that subagent_type. Turn the gate off by launching Claude with
S2A_REVIEW_GATE=off, or from the /hooks menu.
"""
import json
import os
import re
import shlex
import subprocess
import sys


def git(repo, *args):
    r = subprocess.run(["git", "-C", repo, *args], capture_output=True, text=True)
    return r.stdout.strip() if r.returncode == 0 else None


def find_repo(command, cwd):
    candidates = []
    for m in re.finditer(r"(?:^|[;&|]\s*)cd\s+(\"[^\"]+\"|'[^']+'|\S+)", command):
        path = os.path.expanduser(m.group(1).strip("\"'"))
        candidates.append(path if os.path.isabs(path) else os.path.join(cwd, path))
    candidates.append(cwd)
    # Claude started in the repository, or in the workspace folder that holds it.
    project = os.environ.get("CLAUDE_PROJECT_DIR", cwd)
    candidates.append(project)
    candidates.append(os.path.join(project, "Scratch2Arduino"))
    for c in candidates:
        top = git(c, "rev-parse", "--show-toplevel")
        if top:
            return top
    return None


def find_base(command, repo):
    try:
        tokens = shlex.split(command)
    except ValueError:
        tokens = command.split()
    for i, t in enumerate(tokens):
        if t.startswith("--base="):
            return t.split("=", 1)[1]
        if t in ("--base", "-B") and i + 1 < len(tokens):
            return tokens[i + 1]
    head = git(repo, "symbolic-ref", "--short", "refs/remotes/origin/HEAD")
    return head.split("/", 1)[1] if head else "main"


def agents_run(transcript_path):
    found = set()
    if not transcript_path or not os.path.exists(transcript_path):
        return found
    with open(transcript_path, errors="ignore") as f:
        for line in f:
            if '"subagent_type"' not in line and '"skill"' not in line:
                continue
            try:
                entry = json.loads(line)
            except ValueError:
                continue
            for c in (entry.get("message") or {}).get("content") or []:
                if not (isinstance(c, dict) and c.get("type") == "tool_use"):
                    continue
                if c.get("name") in ("Agent", "Task"):
                    found.add((c.get("input") or {}).get("subagent_type"))
                elif c.get("name") == "Skill":  # ecc:i18n-sync is a skill, not an agent
                    found.add((c.get("input") or {}).get("skill"))
    return found


def required_agents(files, base):
    if base == "main":
        return {"ecc:security-reviewer": "PR de release vers main"}
    req = {}
    cpp = [f for f in files if re.match(r"(core|apps|firmware)/", f)
           and re.search(r"\.(c|cc|cpp|h|hpp|ino)$|CMakeLists\.txt$", f)]
    ts = [f for f in files if f.startswith("frontend/") and re.search(r"\.(ts|tsx|js|jsx)$", f)]
    texts = [f for f in files if f.startswith(("resources/i18n/", "blocks/")) or f == "frontend/src/i18n.ts"]
    docs = [f for f in files if f.endswith(".md") or f.startswith("docs/")]
    if cpp:
        req["ecc:cpp-reviewer"] = "C++ modifié (%s)" % ", ".join(cpp[:3])
    if ts:
        req["ecc:typescript-reviewer"] = "frontend modifié (%s)" % ", ".join(ts[:3])
    if texts:
        req["ecc:i18n-sync"] = "textes visibles modifiés (%s)" % ", ".join(texts[:3])
    if (cpp or ts or texts) and not docs:
        req["ecc:doc-updater"] = "code modifié sans aucune doc mise à jour"
    return req


def main():
    if os.environ.get("S2A_REVIEW_GATE", "").lower() == "off":
        return
    data = json.load(sys.stdin)
    command = (data.get("tool_input") or {}).get("command", "")
    # Ignore quoted text (echo "gh pr create", commit messages...) and only
    # match gh in command position (start, or after ; & | ( or a newline).
    unquoted = re.sub(r"'[^']*'|\"(?:\\.|[^\"\\])*\"", "''", command)
    if not re.search(r"(?:^|[;&|(\n])\s*(?:\w+=\S*\s+)*gh\s+(?:-R\s+\S+\s+)?pr\s+create\b", unquoted):
        return
    repo = find_repo(command, data.get("cwd") or os.getcwd())
    if not repo:
        return
    base = find_base(command, repo)
    diff = git(repo, "diff", "--name-only", "origin/%s...HEAD" % base)
    if diff is None:
        return
    files = [f for f in diff.splitlines() if f]
    missing = {a: why for a, why in required_agents(files, base).items()
               if a not in agents_run(data.get("transcript_path"))}
    if not missing:
        return
    lines = ["PR bloquée par la règle \"Agents et skills\" de CLAUDE.md. Lance d'abord (outil Skill pour ecc:i18n-sync, outil Agent pour les autres) :"]
    lines += ["- %s : %s" % (a, why) for a, why in missing.items()]
    lines.append("Traite leurs remarques, puis relance la même commande gh pr create.")
    print(json.dumps({"hookSpecificOutput": {
        "hookEventName": "PreToolUse",
        "permissionDecision": "deny",
        "permissionDecisionReason": "\n".join(lines),
    }}, ensure_ascii=False))


if __name__ == "__main__":
    main()
