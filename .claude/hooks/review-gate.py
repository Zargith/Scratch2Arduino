#!/usr/bin/env python3
"""PreToolUse hook (Bash): blocks a pull request creation until the review
agents required by the changed files have run in this session.

Rules (see the "Agents et skills" section of CLAUDE.md and docs/claude-code.md):
  C++ (core/, apps/, firmware/, tools/s2a-cli/) and CMake files -> ecc:cpp-reviewer
  frontend/ (ts, tsx, js...)                                    -> ecc:typescript-reviewer
  Python files (tools/, .claude/hooks/)                         -> ecc:python-reviewer
  Makefile, *.sh, installer/windows/*.iss and *.ps1             -> ecc:code-reviewer
  .github/workflows/                                            -> ecc:security-reviewer
  visible texts (resources/i18n/, blocks/, frontend/src/i18n.ts,
    fr/en CustomMessages of *.iss, new tr("...") in apps/)      -> ecc:i18n-sync (skill)
  code changed but no docs/, README* or CONTRIBUTING* changed   -> ecc:doc-updater
  release PR (dev to main)                                      -> ecc:security-reviewer only
  feature PR to main                                            -> refused: feature PRs go to dev

A review counts when the session transcript holds a successful Agent call with
that subagent_type (Skill call for ecc:i18n-sync) made after the last Edit or
Write of one of the files it covers.

The hook fails open: any unexpected error lets the command run (the settings
add `|| true`), so that a bug here never blocks unrelated work. Turn the gate
off by launching Claude with S2A_REVIEW_GATE=off, or from the /hooks menu.
"""
import json
import os
import re
import subprocess
import sys

RELEASE_BASE = "main"
RELEASE_HEADS = ("dev",)
FEATURE_BASE = "dev"
SHELLS = {"bash", "sh", "zsh", "dash", "ksh"}
KEYWORDS = {"if", "then", "else", "elif", "do", "while", "until", "!", "{", "}"}
ASSIGNMENT = re.compile(r"^[A-Za-z_]\w*=")
WRAPPER_OPTIONS = {  # wrapper -> its options that take a value
    "exec": ("-a",), "nohup": (), "time": (), "sudo": ("-u", "-g", "-C", "-D", "-h"),
    "doas": ("-u",), "env": ("-u", "-C", "-S"), "nice": ("-n",), "timeout": ("-s", "-k"),
    "stdbuf": ("-i", "-o", "-e"), "ionice": ("-c", "-n", "-p"),
    "xargs": ("-I", "-n", "-L", "-P", "-d", "-s", "-E", "-a", "--replace", "--max-args"),
}
GH_VALUE_FLAGS = {
    "-R", "--repo", "--hostname", "-X", "--method", "-f", "-F", "--field", "--raw-field",
    "-H", "--header", "--input", "-q", "--jq", "-t", "--template", "-p", "--preview", "--cache",
    "-B", "--base", "--head", "--title", "-b", "--body", "--body-file", "-a", "--assignee",
    "-l", "--label", "-m", "--milestone", "-r", "--reviewer", "-T", "--project",
}
API_FIELD_FLAGS = ("-f", "-F", "--field", "--raw-field")
MAX_SCRIPT_BYTES = 256 * 1024
MAX_DEPTH = 4


# --- Shell command parsing ----------------------------------------------------

class Command:
    """One simple command: its words, and the scripts nested in it."""

    def __init__(self):
        self.words = []
        self.subs = []  # $(...) and `...`, always run
        self.heredocs = []  # bodies, run only when fed to a shell
        self.herestrings = []
        self.skip_next = False
        self.herestring_next = False


def _balanced(text, i):
    """Content of a $( ... ) starting after "$(" at i, and the index after ")"."""
    depth, quote, start = 1, None, i
    while i < len(text):
        ch = text[i]
        if quote:
            if ch == quote:
                quote = None
        elif ch in "'\"":
            quote = ch
        elif ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
            if depth == 0:
                return text[start:i], i + 1
        i += 1
    return text[start:], len(text)


def _read_delimiter(text, i):
    while i < len(text) and text[i] in " \t":
        i += 1
    if i < len(text) and text[i] in "'\"":
        end = text.find(text[i], i + 1)
        end = len(text) if end < 0 else end
        return text[i + 1:end], end + 1
    start = i
    while i < len(text) and text[i] not in " \t\n;&|()<>":
        i += 1
    return text[start:i].replace("\\", ""), i


def _read_heredoc(text, i, delimiter, strip_tabs):
    lines = []
    while i < len(text):
        end = text.find("\n", i)
        end = len(text) if end < 0 else end
        line = text[i:end]
        i = end + 1
        if (line.lstrip("\t") if strip_tabs else line) == delimiter:
            break
        lines.append(line)
    return "\n".join(lines), i


class _Splitter:
    """Splits a shell script into simple commands (quotes, substitutions,
    heredocs, comments and redirections handled well enough for a guard)."""

    def __init__(self, text):
        self.text, self.i = text, 0
        self.commands, self.cur, self.word = [], Command(), None
        self.heredocs = []  # (delimiter, strip_tabs, command) waiting for a newline

    def add(self, chars):
        self.word = (self.word or "") + chars

    def end_word(self):
        if self.word is None:
            return
        word, cur, self.word = self.word, self.cur, None
        if cur.skip_next:
            cur.skip_next = False
        elif cur.herestring_next:
            cur.herestring_next = False
            cur.herestrings.append(word)
        else:
            cur.words.append(word)

    def end_command(self):
        self.end_word()
        cur = self.cur
        if cur.words or cur.subs or cur.heredocs or cur.herestrings:
            self.commands.append(cur)
        self.cur = Command()

    def double_quoted(self):
        text, i = self.text, self.i + 1
        self.add("")
        while i < len(text) and text[i] != '"':
            if text[i] == "\\" and i + 1 < len(text):
                self.add(text[i + 1] if text[i + 1] in '"\\$`' else text[i:i + 2])
                i += 2
            elif text.startswith("$(", i):
                inner, i = _balanced(text, i + 2)
                self.cur.subs.append(inner)
                self.add("$(" + inner + ")")
            elif text[i] == "`":
                end = text.find("`", i + 1)
                end = len(text) if end < 0 else end
                self.cur.subs.append(text[i + 1:end])
                i = end + 1
            else:
                self.add(text[i])
                i += 1
        self.i = i + 1

    def redirection(self):
        if self.word is not None and self.word.isdigit():
            self.word = None  # file descriptor of 2>&1
        self.end_word()
        if self.text.startswith("<<<", self.i):
            self.i += 3
            self.cur.herestring_next = True
        elif self.text.startswith("<<", self.i):
            self.i += 2
            strip_tabs = self.text.startswith("-", self.i)
            delimiter, self.i = _read_delimiter(self.text, self.i + strip_tabs)
            self.heredocs.append((delimiter, strip_tabs, self.cur))
        else:
            self.i += 1
            while self.i < len(self.text) and self.text[self.i] in ">&|":
                self.i += 1
            self.cur.skip_next = True

    def newline(self):
        self.end_command()
        self.i += 1
        for delimiter, strip_tabs, command in self.heredocs:
            body, self.i = _read_heredoc(self.text, self.i, delimiter, strip_tabs)
            command.heredocs.append(body)
        self.heredocs = []

    def step(self):
        text, i = self.text, self.i
        ch = text[i]
        if ch == "\\" and i + 1 < len(text):
            if text[i + 1] != "\n":
                self.add(text[i + 1])
            self.i += 2
        elif ch == "'":
            end = text.find("'", i + 1)
            end = len(text) if end < 0 else end
            self.add(text[i + 1:end])
            self.i = end + 1
        elif ch == '"':
            self.double_quoted()
        elif text.startswith("$(", i):
            inner, self.i = _balanced(text, i + 2)
            self.cur.subs.append(inner)
            self.add("$(" + inner + ")")
        elif ch == "`":
            end = text.find("`", i + 1)
            end = len(text) if end < 0 else end
            self.cur.subs.append(text[i + 1:end])
            self.i = end + 1
        elif ch == "#" and self.word is None:
            end = text.find("\n", i)
            self.i = len(text) if end < 0 else end
        elif ch in "<>":
            self.redirection()
        elif ch in " \t\r":
            self.end_word()
            self.i += 1
        elif ch == "\n":
            self.newline()
        elif ch in ";&|()":
            self.end_command()
            self.i += 1
        else:
            self.add(ch)
            self.i += 1

    def run(self):
        while self.i < len(self.text):
            self.step()
        self.end_command()
        return self.commands


def split_commands(text):
    return _Splitter(text).run()


def strip_wrappers(words):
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


def _skip_options(words, i, with_value):
    while i < len(words) and words[i].startswith("-") and words[i] != "-":
        if words[i] == "--":
            return i + 1
        i += 2 if words[i] in with_value else 1
    return i


# --- gh invocations -----------------------------------------------------------

def gh_positionals(args):
    positionals, i = [], 0
    while i < len(args):
        if args[i] in GH_VALUE_FLAGS:
            i += 2
            continue
        if not args[i].startswith("-"):
            positionals.append(args[i])
        i += 1
    return positionals


def api_method(args):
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


def is_pr_creation(args):
    """True when `gh <args>` creates a pull request."""
    positionals = gh_positionals(args)
    if positionals[:2] in (["pr", "create"], ["pr", "new"]):
        return True
    if len(positionals) < 2 or positionals[0] != "api":
        return False
    endpoint = positionals[1].split("?")[0]
    if endpoint == "graphql":
        return any("createPullRequest" in arg for arg in args)
    return bool(re.search(r"(^|/)pulls/?$", endpoint)) and api_method(args) == "POST"


def _read_script(path, cwd):
    path = os.path.join(cwd or os.getcwd(), os.path.expanduser(path))
    try:
        if os.path.isfile(path) and os.path.getsize(path) <= MAX_SCRIPT_BYTES:
            with open(path, errors="ignore") as f:
                return f.read()
    except OSError:
        pass
    return None


def _shell_inline_script(args):
    """Script of `bash -c '...'` (also -lc, -ec...), else None."""
    for i, arg in enumerate(args):
        if not arg.startswith("-"):
            return None
        if not arg.startswith("--") and "c" in arg[1:]:
            return args[i + 1] if i + 1 < len(args) else ""
    return None


def _nested_scripts(cmd, words, cwd):
    """Scripts run by this command: bash -c, eval, heredoc fed to a shell,
    wrapper script."""
    name = os.path.basename(words[0])
    if name == "eval":
        return [" ".join(words[1:])]
    if name in SHELLS:
        inline = _shell_inline_script(words[1:])
        if inline is not None:
            return [inline]
        scripts = cmd.heredocs + cmd.herestrings
        files = [w for w in words[1:] if not w.startswith("-")][:1]
        return scripts + [s for s in (_read_script(f, cwd) for f in files) if s]
    if (name in ("source", ".") and len(words) > 1) or words[0].endswith(".sh") or words[0].startswith("./"):
        script = _read_script(words[1] if name in ("source", ".") else words[0], cwd)
        return [script] if script else []
    return []


def pr_creations(script, cwd=None, depth=0):
    """gh argument lists of the pull request creations run by a Bash command."""
    found = []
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


def pr_target(args):
    """(base, head) given on the command line, None when not given."""
    found = {"base": None, "head": None}
    names = {"--base": "base", "-B": "base", "--head": "head", "-H": "head"}
    for i, arg in enumerate(args):
        nxt = args[i + 1] if i + 1 < len(args) else ""
        if arg in names and nxt:
            found[names[arg]] = nxt
        elif arg.startswith(("--base=", "--head=")):
            key, value = arg[2:].split("=", 1)
            found[key] = value
        elif arg in API_FIELD_FLAGS and re.match(r"(base|head)=", nxt):
            key, value = nxt.split("=", 1)
            found[key] = value
        m = re.search(r"(base|head)RefName:\s*\\?\"?([\w./-]+)", arg)
        if m:
            found[m.group(1)] = m.group(2)
    return found["base"], found["head"]


def cd_targets(script):
    return [c.words[1] for c in split_commands(script) if len(c.words) > 1 and c.words[0] in ("cd", "pushd")]


# --- Repository ---------------------------------------------------------------

def run(cmd, cwd=None, timeout=10):
    try:
        r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, timeout=timeout)
    except (OSError, subprocess.SubprocessError):
        return None
    return r.stdout.strip() if r.returncode == 0 else None


def git(repo, *args):
    return run(["git", "-C", repo, *args])


def find_repo(command, cwd):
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


def choose_base(explicit, head, sources):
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


def base_sources(repo):
    return [
        ("origin/HEAD", lambda: git(repo, "symbolic-ref", "--short", "refs/remotes/origin/HEAD")),
        ("gh repo view", lambda: run(["gh", "repo", "view", "--json", "defaultBranchRef",
                                      "-q", ".defaultBranchRef.name"], cwd=repo, timeout=8)),
        ("upstream", lambda: git(repo, "rev-parse", "--abbrev-ref", "--symbolic-full-name", "@{upstream}")),
    ]


def diff_against(repo, base, head_ref, *extra):
    for ref in ("origin/" + base, base):
        out = git(repo, "diff", *extra, f"{ref}...{head_ref}")
        if out is not None:
            return out
    return None


def visible_text_files(unified_diff):
    """Files whose added lines hold visible texts: fr/en CustomMessages of an
    Inno Setup script, or a tr("key") call (bridge messages) in apps/."""
    found, current = [], None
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

def is_cpp(f):
    if re.match(r"(core|apps|firmware|tools/s2a-cli)/", f) and re.search(r"\.(c|cc|cpp|cxx|h|hh|hpp|ino)$", f):
        return True
    name = os.path.basename(f)
    return (name in ("CMakeLists.txt", "CMakePresets.json") or f.endswith((".cmake", ".cmake.in"))
            or (f.startswith("cmake/") and f.endswith(".in")))


def is_doc(f):
    if f.startswith(("graphify-out/", ".claude/")):
        return False
    return f.startswith("docs/") or os.path.basename(f).startswith(("README", "CONTRIBUTING"))


GROUPS = [  # (agent, reason, test)
    ("ecc:cpp-reviewer", "C++ ou CMake modifié", is_cpp),
    ("ecc:typescript-reviewer", "frontend modifié",
     lambda f: f.startswith("frontend/") and bool(re.search(r"\.(ts|tsx|js|jsx|mjs|cjs|mts|cts)$", f))),
    ("ecc:python-reviewer", "Python modifié", lambda f: f.endswith(".py") and not f.startswith("graphify-out/")),
    ("ecc:code-reviewer", "scripts, Makefile ou installeur modifiés",
     lambda f: os.path.basename(f) == "Makefile" or f.endswith((".sh", ".ps1", ".iss"))),
    ("ecc:security-reviewer", "workflow CI modifié", lambda f: f.startswith(".github/workflows/")),
]
TEXT_PREFIXES = ("resources/i18n/", "blocks/")


def required_agents(files, release, text_files=()):
    """{agent: (reason, files it covers)}. An edit of one of these files after
    the agent ran means it has to run again."""
    if release:
        return {"ecc:security-reviewer": ("PR de release vers main", list(files))}
    req, code = {}, []
    for agent, reason, test in GROUPS:
        matched = [f for f in files if test(f)]
        if matched:
            req[agent] = ("{} ({})".format(reason, ", ".join(matched[:3])), matched)
            code += matched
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


def short_name(agent):
    return agent.split(":", 1)[1] if agent and agent.startswith("ecc:") else agent


def _text_of(content):
    if isinstance(content, str):
        return content
    if isinstance(content, list):
        return " ".join(c.get("text", "") for c in content if isinstance(c, dict))
    return ""


def read_transcript(lines):
    """(edits, agents) of the main session, in order: edits = [(index, path)],
    agents = [(index, short name)], without the failed or refused calls."""
    uses, failed, statuses = [], set(), {}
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
        if entry.get("type") == "user":
            for tool_id, status in NOTIFICATION.findall(_text_of(content)):
                statuses[tool_id] = status
        for c in content if isinstance(content, list) else []:
            if not isinstance(c, dict):
                continue
            if c.get("type") == "tool_result" and c.get("is_error"):
                failed.add(c.get("tool_use_id"))
            elif c.get("type") == "tool_use" and entry.get("type") == "assistant":
                uses.append((index, c))
    failed |= {t for t, s in statuses.items() if s.lower() in FAILED_STATUSES}
    edits, agents = [], []
    for index, use in uses:
        if use.get("id") in failed:
            continue
        name, args = use.get("name"), use.get("input") or {}
        if name in EDIT_TOOLS:
            edits.append((index, args.get("file_path") or args.get("notebook_path") or ""))
        elif name in ("Agent", "Task"):
            agents.append((index, short_name(args.get("subagent_type") or "general-purpose")))
        elif name == "Skill":
            agents.append((index, short_name(args.get("skill"))))
    return edits, agents


def relative_to(path, repo):
    if not path or not repo:
        return None
    path, repo = os.path.realpath(path), os.path.realpath(repo)
    return os.path.relpath(path, repo) if path.startswith(repo + os.sep) else None


def missing_reviews(required, edits, agents, repo):
    """{agent: reason} of the required reviews not run after the last edit of
    the files they cover."""
    missing = {}
    for agent, (reason, covered) in required.items():
        covered = set(covered)
        last_edit = max((i for i, p in edits if relative_to(p, repo) in covered), default=-1)
        runs = [i for i, a in agents if a == short_name(agent)]
        if any(i > last_edit for i in runs):
            continue
        if runs:
            reason += " ; lancé avant la dernière modification de ces fichiers, à relancer"
        missing[agent] = reason
    return missing


def agents_from(transcript_path):
    if not transcript_path or not os.path.exists(transcript_path):
        return [], []
    with open(transcript_path, errors="ignore") as f:
        return read_transcript(f)


# --- Hook ---------------------------------------------------------------------

def deny(lines):
    print(json.dumps({"hookSpecificOutput": {
        "hookEventName": "PreToolUse",
        "permissionDecision": "deny",
        "permissionDecisionReason": "\n".join(lines),
    }}, ensure_ascii=False))


def warn(message):
    print(json.dumps({"systemMessage": message}, ensure_ascii=False))


def check(args, repo, transcript_path):
    explicit_base, explicit_head = pr_target(args)
    current = git(repo, "rev-parse", "--abbrev-ref", "HEAD")
    head = explicit_head.split(":")[-1] if explicit_head else current
    base, source = choose_base(explicit_base, head, base_sources(repo))
    if base == RELEASE_BASE and head not in RELEASE_HEADS:
        deny([f"PR vers {base} depuis {head} refusée (base trouvée par {source}) : seules les PR de release "
              f"(de dev vers main) vont vers main. Une PR de fonctionnalité va vers dev : "
              f"relance avec --base {FEATURE_BASE}."])
        return
    note = []
    if base is None:
        base = FEATURE_BASE
        note = [f"(branche de base inconnue : règles des PR vers {FEATURE_BASE} appliquées)"]
    head_ref = head if explicit_head and git(repo, "rev-parse", "--verify", "--quiet", head) else "HEAD"
    diff = diff_against(repo, base, head_ref, "--name-only")
    if diff is None:
        warn(f"review-gate : impossible de lister les fichiers modifiés contre origin/{base} (git fetch ?), "
             "revues non vérifiées.")
        return
    files = [f for f in diff.splitlines() if f]
    text_files = visible_text_files(diff_against(repo, base, head_ref, "-U0", "--", "apps", "installer") or "")
    required = required_agents(files, base == RELEASE_BASE, text_files)
    edits, agents = agents_from(transcript_path)
    missing = missing_reviews(required, edits, agents, repo)
    if not missing:
        return
    lines = ["PR bloquée par la règle \"Agents et skills\" de CLAUDE.md. Lance d'abord "
             "(outil Skill pour ecc:i18n-sync, outil Agent pour les autres) :", *note]
    lines += [f"- {a} : {why}" for a, why in missing.items()]
    lines.append("Traite leurs remarques, puis relance la même commande.")
    deny(lines)


def main():
    if os.environ.get("S2A_REVIEW_GATE", "").lower() == "off":
        return
    data = json.load(sys.stdin)
    command = (data.get("tool_input") or {}).get("command", "")
    if not isinstance(command, str) or "gh" not in command:
        return
    cwd = data.get("cwd") or os.getcwd()
    creations = pr_creations(command, cwd)
    if not creations:
        return
    repo = find_repo(command, cwd)
    if repo:
        check(creations[0], repo, data.get("transcript_path"))


if __name__ == "__main__":
    main()
