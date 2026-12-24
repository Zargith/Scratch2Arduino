#!/usr/bin/env python3
"""PreToolUse hook (Bash): blocks a pull request creation until the review
agents required by the changed files have run in this session.

Rules (see the "Agents et skills" section of CLAUDE.md and docs/claude-code.md):
  C++ (core/, apps/, firmware/, tools/emboite-cli/) and CMake files -> ecc:cpp-reviewer
  frontend/ (ts, tsx, js...)                                    -> ecc:typescript-reviewer
  Python files (tools/, .claude/hooks/)                         -> ecc:python-reviewer
  Makefile, *.sh, installer/windows/*.iss and *.ps1             -> ecc:code-reviewer
  .github/workflows/                                            -> ecc:security-reviewer
  visible texts (resources/i18n/, blocks/, frontend/src/i18n.ts,
    fr/en CustomMessages of *.iss, new tr("...") in apps/)      -> ecc:i18n-sync (skill)
  code changed but no docs/, README* or CONTRIBUTING* changed   -> ecc:doc-updater
  release PR (dev to main)                                      -> ecc:security-reviewer only
  feature PR to main                                            -> refused: feature PRs go to dev
                                                                   (REFUSE_FEATURE_PR_TO_MAIN)

A review counts when the session transcript holds a successful Agent call with
that subagent_type (Skill call for ecc:i18n-sync) made after the last Edit or
Write of one of the files it covers; a background agent counts once its
completion notification arrived.

The hook fails open: any unexpected error lets the command run, so that a bug
here never blocks unrelated work (set EMBOITE_REVIEW_GATE_DEBUG=1 to see it on
stderr). Turn the gate off by launching Claude with EMBOITE_REVIEW_GATE=off, or
from the /hooks menu.
"""
from __future__ import annotations

import json
import os
import re
import subprocess
import sys
from collections.abc import Callable, Iterable

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from shellsplit import Command, split_commands

RELEASE_BASE = "main"
RELEASE_HEADS = ("dev",)
FEATURE_BASE = "dev"
# Project rule: feature PRs go to dev. Set to False to drop the refusal of a
# PR to main whose head is not dev (it then gets the release rule).
REFUSE_FEATURE_PR_TO_MAIN = True
SHELLS = {"bash", "sh", "zsh", "dash", "ksh"}
KEYWORDS = {"if", "then", "else", "elif", "do", "while", "until", "!", "{", "}"}
ASSIGNMENT = re.compile(r"^[A-Za-z_]\w*=")
WRAPPER_OPTIONS = {  # wrapper -> its options that take a value
    "exec": ("-a",), "nohup": (), "time": (), "sudo": ("-u", "-g", "-C", "-D", "-h"),
    "doas": ("-u",), "env": ("-u", "-C", "-S"), "nice": ("-n",), "timeout": ("-s", "-k"),
    "stdbuf": ("-i", "-o", "-e"), "ionice": ("-c", "-n", "-p"),
    "xargs": ("-I", "-n", "-L", "-P", "-d", "-s", "-E", "-a", "--replace", "--max-args"),
}
GH_GLOBAL_VALUE_FLAGS = {"-R", "--repo", "--hostname"}
PR_CREATE_VALUE_FLAGS = {
    "-B", "--base", "-H", "--head", "-t", "--title", "-b", "--body", "-F", "--body-file",
    "-a", "--assignee", "-l", "--label", "-m", "--milestone", "-r", "--reviewer",
    "-T", "--template", "-p", "--project", "--recover",
}
API_VALUE_FLAGS = {
    "-X", "--method", "-f", "-F", "--field", "--raw-field", "-H", "--header", "--input",
    "-q", "--jq", "-t", "--template", "-p", "--preview", "--cache",
}
API_FIELD_FLAGS = ("-f", "-F", "--field", "--raw-field")
REF_NAME = re.compile(r"^(?!-)(?!.*\.\.)(?!.*//)[A-Za-z0-9._/@+-]+$")
MAX_COMMAND_CHARS = 1024 * 1024
MAX_SCRIPT_BYTES = 256 * 1024
MAX_DEPTH = 4


# --- Command words --------------------------------------------------------------

def strip_wrappers(words: list[str]) -> list[str]:
    """Drops variable assignments, keywords and wrappers (sudo, env, xargs,
    command...) in front of the real command. [] for `command -v gh`."""
    i = 0
    while i < len(words):
        word, name = words[i], os.path.basename(words[i])
        if ASSIGNMENT.match(word) or word in KEYWORDS:
            i += 1
        elif name in ("command", "builtin"):
            if i + 1 < len(words) and words[i + 1] in ("-v", "-V"):
                return []
            i += 2 if i + 1 < len(words) and words[i + 1] == "-p" else 1
        elif name in WRAPPER_OPTIONS:
            i = _skip_options(words, i + 1, WRAPPER_OPTIONS[name])
            if name == "timeout" and i < len(words):
                i += 1  # the duration
        else:
            return words[i:]
    return []


def _skip_options(words: list[str], i: int, with_value: Iterable[str]) -> int:
    while i < len(words) and words[i].startswith("-") and words[i] != "-":
        if words[i] == "--":
            return i + 1
        i += 2 if words[i] in with_value else 1
    return i


def expand_short_flags(args: list[str], value_flags: set[str]) -> list[str]:
    """Splits clusters of short flags: -fB dev gives -f -B dev, -Bdev gives -B dev."""
    out: list[str] = []
    for arg in args:
        if not re.match(r"^-[A-Za-z]{2,}", arg) or arg in value_flags:
            out.append(arg)
            continue
        for k, letter in enumerate(arg[1:], start=1):
            out.append("-" + letter)
            if "-" + letter in value_flags:
                if k + 1 < len(arg):
                    out.append(arg[k + 1:])
                break
    return out


# --- gh invocations -----------------------------------------------------------

def gh_positionals(args: list[str], value_flags: set[str]) -> list[str]:
    positionals, i = [], 0
    while i < len(args):
        if args[i] in value_flags:
            i += 2
            continue
        if not args[i].startswith("-"):
            positionals.append(args[i])
        i += 1
    return positionals


def api_method(args: list[str]) -> str:
    method, has_fields = None, False
    for i, arg in enumerate(args):
        if arg in ("-X", "--method") and i + 1 < len(args):
            method = args[i + 1]
        elif arg.startswith("--method="):
            method = arg.split("=", 1)[1]
        elif arg.startswith("-X") and len(arg) > 2:
            method = arg[2:]
        elif arg in API_FIELD_FLAGS or arg == "--input" or arg.startswith(("--field=", "--raw-field=")):
            has_fields = True
    if method:
        return method.upper()
    return "POST" if has_fields else "GET"


def pr_kind(args: list[str]) -> str | None:
    """"create" for gh pr create, "api" for an API call creating a PR, else None."""
    positionals = gh_positionals(args, GH_GLOBAL_VALUE_FLAGS | API_VALUE_FLAGS)
    if positionals[:2] in (["pr", "create"], ["pr", "new"]):
        return "create"
    if len(positionals) < 2 or positionals[0] != "api":
        return None
    endpoint = positionals[1].split("?")[0]
    if endpoint == "graphql":
        return "api" if any("createPullRequest" in arg for arg in args) else None
    if re.search(r"(^|/)pulls/?$", endpoint) and api_method(args) == "POST":
        return "api"
    return None


def is_pr_creation(args: list[str]) -> bool:
    return pr_kind(args) is not None


def pr_create_target(args: list[str]) -> tuple[str | None, str | None]:
    """(base, head) of `gh pr create`, None when not given."""
    found: dict[str, str | None] = {"base": None, "head": None}
    names = {"--base": "base", "-B": "base", "--head": "head", "-H": "head"}
    args = expand_short_flags(args, PR_CREATE_VALUE_FLAGS | GH_GLOBAL_VALUE_FLAGS)
    i = 0
    while i < len(args):
        arg = args[i]
        if arg in names and i + 1 < len(args):
            found[names[arg]] = args[i + 1]
        elif arg.startswith(("--base=", "--head=")):
            key, value = arg[2:].split("=", 1)
            found[key] = value
        i += 2 if arg in PR_CREATE_VALUE_FLAGS | GH_GLOBAL_VALUE_FLAGS else 1
    return found["base"], found["head"]


def api_target(args: list[str]) -> tuple[str | None, str | None]:
    """(base, head) of an API call: fields base= and head=, or GraphQL baseRefName."""
    found: dict[str, str | None] = {"base": None, "head": None}
    for i, arg in enumerate(args):
        nxt = args[i + 1] if i + 1 < len(args) else ""
        field = nxt if arg in API_FIELD_FLAGS else arg.split("=", 1)[1] if arg.startswith("--field=") else ""
        if re.match(r"(base|head)=", field):
            key, value = field.split("=", 1)
            found[key] = value
        m = re.search(r"(base|head)RefName:\s*\\?\"?([\w./-]+)", arg)
        if m:
            found[m.group(1)] = m.group(2)
    return found["base"], found["head"]


def pr_target(args: list[str]) -> tuple[str | None, str | None]:
    return api_target(args) if pr_kind(args) == "api" else pr_create_target(args)


# --- Nested scripts -------------------------------------------------------------

def _allowed_roots(cwd: str) -> list[str]:
    roots = [cwd, os.environ.get("CLAUDE_PROJECT_DIR", "")]
    return [os.path.realpath(r) for r in roots if r]


def read_script(path: str, cwd: str | None) -> str | None:
    """Text of a wrapper script under cwd or the project, up to MAX_SCRIPT_BYTES."""
    cwd = cwd or os.getcwd()
    real = os.path.realpath(os.path.join(cwd, os.path.expanduser(path)))
    if not any(real.startswith(root + os.sep) for root in _allowed_roots(cwd)):
        return None
    try:
        with open(real, errors="ignore") as f:
            stat = os.fstat(f.fileno())
            if not os.path.isfile(real) or stat.st_size > MAX_SCRIPT_BYTES:
                return None
            return f.read(MAX_SCRIPT_BYTES)
    except OSError:
        return None


def _shell_inline_script(args: list[str]) -> str | None:
    """Script of `bash -c '...'` (also -lc, -ec...), else None."""
    for i, arg in enumerate(args):
        if not arg.startswith("-"):
            return None
        if not arg.startswith("--") and "c" in arg[1:]:
            return args[i + 1] if i + 1 < len(args) else ""
    return None


def _nested_scripts(cmd: Command, words: list[str], cwd: str | None) -> list[str]:
    """Scripts run by this command: bash -c, eval, heredoc fed to a shell,
    wrapper script."""
    name = os.path.basename(words[0])
    if name == "eval":
        return [" ".join(words[1:])]
    if name in SHELLS:
        inline = _shell_inline_script(words[1:])
        if inline is not None:
            return [inline]
        files = [w for w in words[1:] if not w.startswith("-")][:1]
        return cmd.heredocs + cmd.herestrings + [s for s in (read_script(f, cwd) for f in files) if s]
    if name in ("source", ".") and len(words) > 1:
        path = words[1]
    elif words[0].endswith(".sh") or words[0].startswith("./"):
        path = words[0]
    else:
        return []
    script = read_script(path, cwd)
    return [script] if script else []


def pr_creations(script: str, cwd: str | None = None, depth: int = 0) -> list[list[str]]:
    """gh argument lists of the pull request creations run by a Bash command."""
    found: list[list[str]] = []
    if depth > MAX_DEPTH:
        return found
    for cmd in split_commands(script):
        for sub in cmd.subs:
            found += pr_creations(sub, cwd, depth + 1)
        words = strip_wrappers(cmd.words)
        if not words:
            continue
        if os.path.basename(words[0]) == "gh":
            if is_pr_creation(words[1:]):
                found.append(words[1:])
            continue
        for nested in _nested_scripts(cmd, words, cwd):
            found += pr_creations(nested, cwd, depth + 1)
    return found


def cd_targets(script: str) -> list[str]:
    return [c.words[1] for c in split_commands(script) if len(c.words) > 1 and c.words[0] in ("cd", "pushd")]


# --- Repository ---------------------------------------------------------------

def run(cmd: list[str], cwd: str | None = None, timeout: int = 10) -> str | None:
    try:
        r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, timeout=timeout)
    except (OSError, subprocess.SubprocessError):
        return None
    return r.stdout.strip() if r.returncode == 0 else None


def git(repo: str, *args: str) -> str | None:
    # No fsmonitor: the folders come from the command text.
    return run(["git", "-c", "core.fsmonitor=false", "-C", repo, *args])


def valid_ref(name: str | None) -> bool:
    """Branch name safe to give to git (no option, no range)."""
    return bool(name) and bool(REF_NAME.match(name or ""))


def find_repo(command: str, cwd: str) -> str | None:
    candidates = []
    for target in cd_targets(command):
        path = os.path.expanduser(target)
        candidates.append(path if os.path.isabs(path) else os.path.join(cwd, path))
    candidates.append(cwd)
    # Claude started in the repository, or in the workspace folder that holds it.
    project = os.environ.get("CLAUDE_PROJECT_DIR", cwd)
    candidates += [project, os.path.join(project, "Scratch2Arduino")]
    for c in candidates:
        top = git(c, "rev-parse", "--show-toplevel") if os.path.isdir(c) else None
        if top:
            return top
    return None


Source = tuple[str, Callable[[], "str | None"]]


def choose_base(explicit: str | None, head: str | None, sources: list[Source]) -> tuple[str | None, str | None]:
    """Base branch: --base, else the first source (label, callable) that
    answers. An upstream that is the branch itself is no base. (None, None)
    when nothing is known: never guess the release branch."""
    if explicit:
        return explicit, "--base"
    for label, source in sources:
        value = source()
        if not value:
            continue
        value = value.split("/", 1)[1] if value.startswith("origin/") else value
        if label == "upstream" and value == head:
            continue
        return value, label
    return None, None


def base_sources(repo: str) -> list[Source]:
    return [
        ("origin/HEAD", lambda: git(repo, "symbolic-ref", "--short", "refs/remotes/origin/HEAD")),
        ("gh repo view", lambda: run(["gh", "repo", "view", "--json", "defaultBranchRef",
                                      "-q", ".defaultBranchRef.name"], cwd=repo, timeout=8)),
        ("upstream", lambda: git(repo, "rev-parse", "--abbrev-ref", "--symbolic-full-name", "@{upstream}")),
    ]


def diff_against(repo: str, base: str, head_ref: str, *extra: str) -> str | None:
    options = [e for e in extra if e.startswith("-") and e != "--"]
    paths = list(extra[extra.index("--"):]) if "--" in extra else []
    for ref in ("origin/" + base, base):
        out = git(repo, "diff", *options, "--end-of-options", f"{ref}...{head_ref}", *paths)
        if out is not None:
            return out
    return None


def visible_text_files(unified_diff: str) -> list[str]:
    """Files whose added lines hold visible texts: fr/en CustomMessages of an
    Inno Setup script, or a tr("key") call (bridge messages) in apps/."""
    found: list[str] = []
    current = None
    for line in unified_diff.splitlines():
        if line.startswith("+++ "):
            current = line[6:] if line.startswith("+++ b/") else None
            continue
        if not current or not line.startswith("+") or current in found:
            continue
        added = line[1:]
        inno_message = current.endswith(".iss") and re.match(r"\s*(french|english)\.\w+\s*=", added)
        bridge_message = current.startswith("apps/") and re.search(r"\btr\(\s*\"", added)
        if inno_message or bridge_message:
            found.append(current)
    return found


# --- Required reviews ---------------------------------------------------------

def is_cpp(f: str) -> bool:
    if re.match(r"(core|apps|firmware|tools/emboite-cli)/", f) and re.search(r"\.(c|cc|cpp|cxx|h|hh|hpp|ino)$", f):
        return True
    name = os.path.basename(f)
    return (name in ("CMakeLists.txt", "CMakePresets.json") or f.endswith((".cmake", ".cmake.in"))
            or (f.startswith("cmake/") and f.endswith(".in")))


def is_doc(f: str) -> bool:
    if f.startswith(("graphify-out/", ".claude/")):
        return False
    return f.startswith("docs/") or os.path.basename(f).startswith(("README", "CONTRIBUTING"))


GROUPS: list[tuple[str, str, Callable[[str], bool]]] = [  # (agent, reason, test)
    ("ecc:cpp-reviewer", "C++ ou CMake modifié", is_cpp),
    ("ecc:typescript-reviewer", "frontend modifié",
     lambda f: f.startswith("frontend/") and bool(re.search(r"\.(ts|tsx|js|jsx|mjs|cjs|mts|cts)$", f))),
    ("ecc:python-reviewer", "Python modifié", lambda f: f.endswith(".py") and not f.startswith("graphify-out/")),
    ("ecc:code-reviewer", "scripts, Makefile ou installeur modifiés",
     lambda f: os.path.basename(f) == "Makefile" or f.endswith((".sh", ".ps1", ".iss"))),
    ("ecc:security-reviewer", "workflow CI modifié", lambda f: f.startswith(".github/workflows/")),
]
TEXT_PREFIXES = ("resources/i18n/", "blocks/")
Required = dict[str, tuple[str, list[str]]]


def required_agents(files: list[str], release: bool, text_files: Iterable[str] = ()) -> Required:
    """{agent: (reason, files it covers)}. An edit of one of these files after
    the agent ran means it has to run again."""
    if release:
        return {"ecc:security-reviewer": ("PR de release vers main", list(files))}
    req: Required = {}
    code: list[str] = []
    for agent, reason, test in GROUPS:
        matched = [f for f in files if test(f)]
        if matched:
            req[agent] = ("{} ({})".format(reason, ", ".join(matched[:3])), matched)
            code += matched
    text_files = set(text_files)
    texts = [f for f in files
             if f.startswith(TEXT_PREFIXES) or f == "frontend/src/i18n.ts" or f in text_files]
    if texts:
        req["ecc:i18n-sync"] = ("textes visibles modifiés ({})".format(", ".join(texts[:3])), texts)
        code += texts
    if code and not any(is_doc(f) for f in files):
        req["ecc:doc-updater"] = ("code modifié sans doc mise à jour (docs/, README, CONTRIBUTING)",
                                  sorted(set(code)))
    return req


# --- Session transcript ---------------------------------------------------------

EDIT_TOOLS = ("Edit", "Write", "MultiEdit", "NotebookEdit")
FAILED_STATUSES = {"failed", "killed", "error", "cancelled", "canceled", "stopped"}
NOTIFICATION = re.compile(r"<tool-use-id>([^<]+)</tool-use-id>.*?<status>(\w+)</status>", re.S)
DONE, RUNNING = "done", "running"


def short_name(agent: str | None) -> str | None:
    return agent.split(":", 1)[1] if agent and agent.startswith("ecc:") else agent


def _text_of(content: object) -> str:
    if isinstance(content, str):
        return content
    if isinstance(content, list):
        return " ".join(c.get("text", "") for c in content if isinstance(c, dict))
    return ""


def _scan(lines: Iterable[str]) -> tuple[list, set, set, dict]:
    """Tool uses of the main session, failed ids, background ids, last notification status."""
    uses, failed, background, statuses = [], set(), set(), {}
    for index, line in enumerate(lines):
        if '"tool_use"' not in line and '"tool_result"' not in line and "<tool-use-id>" not in line:
            continue
        try:
            entry = json.loads(line)
        except ValueError:
            continue
        if not isinstance(entry, dict) or entry.get("isSidechain"):
            continue
        content = (entry.get("message") or {}).get("content")
        attachment = entry.get("attachment")
        if entry.get("type") == "attachment" and isinstance(attachment, dict):
            # Background agents' end notices are written as a "queued_command" attachment.
            for tool_id, status in NOTIFICATION.findall(_text_of(attachment.get("prompt"))):
                statuses[tool_id] = status.lower()
            continue
        if entry.get("type") == "user":
            for tool_id, status in NOTIFICATION.findall(_text_of(content)):
                statuses[tool_id] = status.lower()
            result = entry.get("toolUseResult")
            if isinstance(result, dict) and (result.get("isAsync") or result.get("status") == "async_launched"):
                background |= {c.get("tool_use_id") for c in content if isinstance(c, dict)} \
                    if isinstance(content, list) else set()
        for c in content if isinstance(content, list) else []:
            if not isinstance(c, dict):
                continue
            if c.get("type") == "tool_result" and c.get("is_error"):
                failed.add(c.get("tool_use_id"))
            elif c.get("type") == "tool_use" and entry.get("type") == "assistant":
                uses.append((index, c))
    return uses, failed, background, statuses


def read_transcript(lines: Iterable[str]) -> tuple[list, list]:
    """(edits, agents) of the main session, in order: edits = [(index, path)],
    agents = [(index, short name, DONE or RUNNING)], without the failed or
    refused calls. A background agent is RUNNING until its notification says
    it completed."""
    uses, failed, background, statuses = _scan(lines)
    failed |= {t for t, s in statuses.items() if s in FAILED_STATUSES}
    edits, agents = [], []
    for index, use in uses:
        tool_id = use.get("id")
        if tool_id in failed:
            continue
        name, args = use.get("name"), use.get("input") or {}
        state = RUNNING if tool_id in background and statuses.get(tool_id) != "completed" else DONE
        if name in EDIT_TOOLS:
            edits.append((index, args.get("file_path") or args.get("notebook_path") or ""))
        elif name in ("Agent", "Task"):
            agents.append((index, short_name(args.get("subagent_type") or "general-purpose"), state))
        elif name == "Skill":
            agents.append((index, short_name(args.get("skill")), DONE))
    return edits, agents


def relative_to(path: str, repo: str) -> str | None:
    if not path or not repo:
        return None
    path, repo = os.path.realpath(path), os.path.realpath(repo)
    return os.path.relpath(path, repo) if path.startswith(repo + os.sep) else None


def missing_reviews(required: Required, edits: list, agents: list, repo: str) -> dict[str, str]:
    """{agent: reason} of the required reviews not run after the last edit of
    the files they cover."""
    missing = {}
    for agent, (reason, covered_files) in required.items():
        covered = set(covered_files)
        last_edit = max((i for i, p in edits if relative_to(p, repo) in covered), default=-1)
        runs = [(i, state) for i, a, state in agents if a == short_name(agent) and i > last_edit]
        if any(state == DONE for _, state in runs):
            continue
        if runs:
            reason += " ; lancé en arrière-plan, pas encore terminé"
        elif any(a == short_name(agent) for _, a, _ in agents):
            reason += " ; lancé avant la dernière modification de ces fichiers, à relancer"
        missing[agent] = reason
    return missing


def agents_from(transcript_path: str | None) -> tuple[list, list]:
    if not transcript_path or not os.path.exists(transcript_path):
        return [], []
    with open(transcript_path, errors="ignore") as f:
        return read_transcript(f)


# --- Hook ---------------------------------------------------------------------

def deny(lines: list[str]) -> None:
    print(json.dumps({"hookSpecificOutput": {
        "hookEventName": "PreToolUse",
        "permissionDecision": "deny",
        "permissionDecisionReason": "\n".join(lines),
    }}, ensure_ascii=False))


def warn(message: str) -> None:
    print(json.dumps({"systemMessage": message}, ensure_ascii=False))


def feature_pr_to_main(base: str | None, head: str | None) -> bool:
    return REFUSE_FEATURE_PR_TO_MAIN and base == RELEASE_BASE and head not in RELEASE_HEADS


def check(args: list[str], repo: str, transcript_path: str | None) -> None:
    explicit_base, explicit_head = pr_target(args)
    if explicit_head:
        explicit_head = explicit_head.split(":")[-1]
    for name in (explicit_base, explicit_head):
        if name is not None and not valid_ref(name):
            warn(f"review-gate : nom de branche inattendu ({name!r}), revues non vérifiées.")
            return
    head = explicit_head or git(repo, "rev-parse", "--abbrev-ref", "HEAD")
    base, source = choose_base(explicit_base, head, base_sources(repo))
    if base is not None and not valid_ref(base):
        warn(f"review-gate : branche de base inattendue ({base!r}), revues non vérifiées.")
        return
    if feature_pr_to_main(base, head):
        deny([f"PR vers {base} depuis {head} refusée (base trouvée par {source}) : seules les PR de release "
              f"(de dev vers main) vont vers main. Une PR de fonctionnalité va vers dev : "
              f"relance avec --base {FEATURE_BASE}."])
        return
    note = []
    if base is None:
        base = FEATURE_BASE
        note = [f"(branche de base inconnue : règles des PR vers {FEATURE_BASE} appliquées)"]
    known_head = explicit_head and git(repo, "rev-parse", "--verify", "--quiet", "--end-of-options", explicit_head)
    head_ref = explicit_head if known_head else "HEAD"
    diff = diff_against(repo, base, head_ref, "--name-only")
    if diff is None:
        warn(f"review-gate : impossible de lister les fichiers modifiés contre origin/{base} (git fetch ?), "
             "revues non vérifiées.")
        return
    files = [f for f in diff.splitlines() if f]
    text_files = visible_text_files(diff_against(repo, base, head_ref, "-U0", "--", "apps", "installer") or "")
    required = required_agents(files, base == RELEASE_BASE, text_files)
    missing = missing_reviews(required, *agents_from(transcript_path), repo)
    if not missing:
        return
    lines = ["PR bloquée par la règle \"Agents et skills\" de CLAUDE.md. Lance d'abord "
             "(outil Skill pour ecc:i18n-sync, outil Agent pour les autres) :", *note]
    lines += [f"- {a} : {why}" for a, why in missing.items()]
    lines.append("Traite leurs remarques, puis relance la même commande.")
    deny(lines)


def gate(data: object) -> None:
    if not isinstance(data, dict):
        return
    command = (data.get("tool_input") or {}).get("command", "")
    if not isinstance(command, str) or len(command) > MAX_COMMAND_CHARS:
        return
    cwd = data.get("cwd") or os.getcwd()
    creations = pr_creations(command, cwd)
    if not creations:
        return
    repo = find_repo(command, cwd)
    if repo:
        check(creations[0], repo, data.get("transcript_path"))


def main() -> None:
    if os.environ.get("EMBOITE_REVIEW_GATE", "").lower() == "off":
        return
    try:
        gate(json.load(sys.stdin))
    except Exception as error:  # fail open: never block work because of a bug here
        if os.environ.get("EMBOITE_REVIEW_GATE_DEBUG"):
            print(f"review-gate: {error!r}", file=sys.stderr)


if __name__ == "__main__":
    main()
