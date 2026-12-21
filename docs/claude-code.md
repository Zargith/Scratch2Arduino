# Claude Code setup

Scratch2Arduino is developed with the help of [Claude Code](https://code.claude.com/docs). This page
lists the skills and agents the project uses, when they run and how they are configured, so that a
contributor using Claude Code gets the same reviews, and anyone else knows what checked a pull request.

Nothing here is needed to build or contribute: these tools only run inside a Claude Code session.

## Where the configuration lives

The configuration is in this repository, in `.claude/`, and applies when Claude Code is started at the
root of the repository:

```text
Scratch2Arduino/                 this repository (start Claude Code here)
└── .claude/
    ├── settings.json            plugin, marketplace, hooks, skill listing budget (shared)
    ├── settings.local.json      personal settings (ignored by git)
    ├── hooks/
    │   ├── review-gate.py       blocks `gh pr create` until the required reviews ran
    │   ├── shellsplit.py        splits a Bash command for review-gate.py
    │   ├── test_review_gate.py  tests of the review gate
    │   ├── reference-repos.sh   updates scratch-blocks and tools-react-components
    │   └── sync-skills.sh       installs the skills of .claude/skills in ~/.claude/skills when missing
    ├── skills/                  skills shared between machines (ponytail, graphify)
    └── rules/                   coding rules loaded in every session
```

The maintainer's workspace also holds the reference repositories next to the repository, and the
project instructions (`CLAUDE.md`, section "Agents et skills"), which Claude Code reads from the parent
folder:

```text
workspace/
├── CLAUDE.md
├── Scratch2Arduino/             this repository
├── scratch-blocks/              reference repository (block editor)
└── tools-react-components/      reference repository (design)
```

The hooks work with Claude Code started either in the repository or in the workspace folder.

## Plugin

All the skills and agents below come from the **ECC** plugin (`ecc@ecc`, version 2.2.3). The settings
declare its marketplace and enable it, so Claude Code offers to install it on the first start; it can
also be installed by hand, for this project only:

```sh
claude plugin install ecc@ecc --scope project    # run from the root of the repository
```

`.claude/settings.json` declares the marketplace, enables the plugin and gives the skill list more room,
so that the descriptions of the skills are not cut (with the default budget of 1 %, `i18n-sync` and
`cpp-testing` showed their name only):

```json
{
  "enabledPlugins": { "ecc@ecc": true },
  "extraKnownMarketplaces": {
    "ecc": { "source": { "source": "git", "url": "https://github.com/affaan-m/ECC.git" } }
  },
  "skillListingBudgetFraction": 0.04
}
```

Skills and agents are called with their plugin prefix: `ecc:cpp-reviewer`. Agents run through the Agent
tool, skills through the Skill tool.

## Agents and skills used by the project

| Name | Kind | Model | Tools | When it runs |
|------|------|-------|-------|--------------|
| `ecc:cpp-reviewer` | agent | sonnet | Read, Grep, Glob, Bash (read only) | After any C++ change (`core/`, `apps/`, `firmware/`), before the pull request |
| `ecc:typescript-reviewer` | agent | sonnet | Read, Grep, Glob, Bash (read only) | After any frontend change (`frontend/`: `.ts`, `.tsx`, `.js`, `.jsx`) |
| `ecc:i18n-sync` | skill | session model | session tools | After any change to visible text (French and English) |
| `ecc:doc-updater` | agent | haiku | Read, Write, Edit, Bash, Grep, Glob | When code changes and no documentation does |
| `ecc:security-reviewer` | agent | sonnet | Read, Grep, Glob, Bash (read only) | Before each release (pull request `dev` to `main`) |
| `ecc:cpp-build-resolver` | agent | sonnet | Read, Write, Edit, Bash, Grep, Glob | When the CMake build or the CI fails |
| `graphify` | skill (repo) | session model | session tools, subagents | To understand the project: built once, queried, refreshed after merges |
| `ponytail` | skill (repo) | session model | session tools | On any coding task: the smallest change that fully solves it, and a short reply |

The model and tools come from each agent's definition in the plugin (`agents/<name>.md`). Reviewers can
read and run commands but never edit: their findings come back to the session, which fixes them.

### `ecc:cpp-reviewer`

- **Checks**: memory safety, modern C++ (C++17), concurrency, performance, error handling.
- **Required for**: files under `core/`, `apps/` or `firmware/` ending in `.c`, `.cc`, `.cpp`, `.h`,
  `.hpp`, `.ino`, or a `CMakeLists.txt`.
- **In this project**: the prompt gives the issue being fixed and the points to look at (threads, the
  three systems, tests). Its findings (CRITICAL, HIGH, MEDIUM, LOW) are fixed before the pull request,
  and the review is summed up in a comment on the pull request.

### `ecc:typescript-reviewer`

- **Checks**: type safety, async code, web security, React and TypeScript idioms.
- **Required for**: `.ts`, `.tsx`, `.js` and `.jsx` files under `frontend/`.

### `ecc:i18n-sync`

- **Does**: keeps the French and English texts in step (missing or stale keys, same placeholders),
  reading where each text appears in the editor.
- **Required for**: `resources/i18n/`, `blocks/` (block labels) and `frontend/src/i18n.ts`.
- It is a **skill**, not an agent: it is called with the Skill tool and runs in the session itself.

### `ecc:doc-updater`

- **Does**: updates the README, the guides (French and English) and the developer documentation.
- **Required for**: a pull request that changes code (C++, frontend or texts) without changing any
  documentation file (`*.md` or `docs/`). The project rule is that every change updates all the
  documents it affects.

### `ecc:security-reviewer`

- **Checks**: secrets, injection, unsafe file paths, downloads, OWASP Top 10.
- **Required for**: release pull requests (`dev` to `main`), and only those: the other reviews already
  ran on each pull request to `dev`.

### `ecc:cpp-build-resolver`

- **Does**: fixes CMake, compile and link errors with the smallest change.
- **Used when**: a build fails locally or in the CI. Not checked by the gate.

### `graphify`

- **Does**: builds a knowledge graph of the repository (code, documentation and how they link) that
  Claude Code queries instead of re-reading files, so that it understands the project faster and keeps
  that knowledge from one session to the next.
- **Comes from**: the `graphify` skill, versioned in `.claude/skills/graphify` and installed in
  `~/.claude/skills` by `sync-skills.sh` when missing (see "Skills shared between machines"), not from
  the ECC plugin. It also needs its Python package `graphifyy` (`pip install graphifyy`) on each
  machine. It needs no API key: code is read by a parser, documentation by subagents of the session.
- **Used**: `/graphify .` at the root of the repository builds the graph in `graphify-out/` (ignored
  by git): `GRAPH_REPORT.md` (summary, main modules, unexpected links), `graph.json` and `graph.html`
  (interactive view). `/graphify . --update` refreshes it after merges, reading only the changed
  files. Questions go through `graphify query "<question>"` or short lookups such as
  `graphify callers <name>` and `graphify importers <file>`.
- **In this project**: the images (screenshots, icons, wiring diagrams) are left out of the graph:
  they are generated or repeated in French and English. Not checked by the gate.
- **Reading it**: the communities are found by the graph, not by the code, and can split the methods
  of one large class into several groups (the Live `Interpreter` is spread over about ten). Before
  drawing a conclusion from a "bridge" node, look at its direct neighbours and at the code. The map
  written for people is [Architecture](architecture.md).
- **After documentation changes**: `--update` can refuse to write the graph because nodes of the
  re-read documents changed names. When every missing node comes from a changed file (or has no file),
  writing it anyway is safe; otherwise rebuild with `/graphify . --force`.

### `ponytail`

- **Does**: "lazy senior developer" mode. On a coding task it looks for the smallest change that fully
  solves the problem (nothing added that was not asked, existing code and libraries first), keeps the
  callers, tests and fixtures the change breaks in scope, and ends its reply with what it skipped or
  did not check. Levels: `lite`, `full` (default), `ultra` (also questions the request).
- **Used**: `/ponytail` (or `/ponytail lite|full|ultra`) in a session; it stays active until "stop
  ponytail". The retrospective of December 2026 ([retrospective-2026-12.md](retrospective-2026-12.md))
  was made with it. Not checked by the gate.

### Skills shared between machines

The skills in `.claude/skills/` are copied to `~/.claude/skills/` when missing, at each session start, by
`.claude/hooks/sync-skills.sh` (a second `SessionStart` hook, next to `reference-repos.sh`), so that
they are available on every machine and when Claude Code starts in the workspace folder above the
repository. The script never overwrites a skill that already exists (graphify rewrites its own copy
when its package is upgraded): to update one, delete `~/.claude/skills/<name>` and start a session.
The workspace folder needs the same hook entry in its `.claude/settings.json` and a copy of the script
in its `.claude/hooks/`, as for the other hooks. The copies outlive the repository: delete
`~/.claude/skills/<name>` to remove a skill.

## Review gate (`review-gate.py`)

A `PreToolUse` hook on Bash refuses a pull request creation while a review required by the changed
files has not run in the session (best effort: see the known gaps below). Configuration in `.claude/settings.json`:

```json
"PreToolUse": [
  {
    "matcher": "Bash",
    "hooks": [
      { "type": "command",
        "command": "python3 \"$CLAUDE_PROJECT_DIR\"/.claude/hooks/review-gate.py 2>/dev/null || true",
        "timeout": 30 }
    ]
  }
]
```

How it decides:

1. It only acts on a command that creates a pull request: `gh pr create` (or `gh pr new`), also behind
   `cd ... &&`, variable assignments, `command`, `env`, `sudo`, `timeout`, `xargs`, inside `$(...)`,
   `bash -c` / `sh -c`, `eval`, a heredoc fed to a shell, or a small wrapper script under the current
   folder or the project run with `bash x.sh`, `./x.sh` or `source x.sh`; and `gh api .../pulls` with POST (or with fields, which makes gh post) or a GraphQL
   `createPullRequest`. Text in quotes, comments and heredocs given to other commands (`cat > f <<EOF`)
   are ignored. A PR body written as `--body "$(cat <<'EOF' ... EOF)"` keeps the options that follow
   it, and short flags can be grouped (`-fB dev`).
2. It finds the repository and the base branch: `--base` / `-B`, else `origin/HEAD`, else
   `gh repo view --json defaultBranchRef`, else the upstream branch (when it is not the branch itself).
   The release rule is never a guess: when no base is found, the rules of a pull request to `dev`
   apply. A branch name that is not a plain name (it starts with `-`, holds `..` or a space) is never
   given to git: the command runs with a warning, without the check.
3. Feature pull requests go to `dev`: a pull request to `main` from any branch other than `dev` is
   refused, with a hint to add `--base dev` (the repository's default branch is `main`, so a plain
   `gh pr create` would target it). This rule is the `REFUSE_FEATURE_PR_TO_MAIN` constant of the hook:
   set it to `False` to drop it (a pull request to `main` then gets the release rule).
4. It lists the changed files with `git diff --name-only origin/<base>...HEAD` and works out the
   required reviews:

   | Changed files | Required |
   |---------------|----------|
   | C++ under `core/`, `apps/`, `firmware/`, `tools/s2a-cli/`; `CMakeLists.txt`, `CMakePresets.json`, `*.cmake`, `cmake/*.in` | `ecc:cpp-reviewer` |
   | `.ts`, `.tsx`, `.js`, `.jsx`, `.mjs`, `.cjs` under `frontend/` | `ecc:typescript-reviewer` |
   | any `*.py` (`tools/`, `.claude/hooks/`) | `ecc:python-reviewer` |
   | `Makefile`, `*.sh` (such as `Scratch2Arduino_installer.sh`), `installer/windows/*.iss` and `*.ps1` | `ecc:code-reviewer` |
   | `.github/workflows/` (permissions, secrets, pinned actions) | `ecc:security-reviewer` |
   | `resources/i18n/`, `blocks/`, `frontend/src/i18n.ts`; added `french.` / `english.` lines of an `.iss` file (`CustomMessages`); added `tr("...")` calls (bridge messages) under `apps/` | `ecc:i18n-sync` (skill) |
   | any of the above, and no file under `docs/` nor any `README*` or `CONTRIBUTING*` (`graphify-out/` and `.claude/` do not count) | `ecc:doc-updater` |
   | release pull request (from `dev` to `main`) | `ecc:security-reviewer` only |

5. A review counts when the session transcript holds a successful Agent call with that
   `subagent_type` (a Skill call for `ecc:i18n-sync`; the bare names without `ecc:` also count), made
   after the last Edit or Write of one of the files that review covers. An edit refused by a hook or a
   failed agent (error result, or a background agent whose notification says it failed) does not
   count, and a background agent only counts once its notification says it completed. Editing the code after its review means running the review again; editing a doc after the
   C++ review does not.
6. Otherwise it denies the command and names the missing reviews and why.

To turn it off for a session, start Claude Code with `S2A_REVIEW_GATE=off`, or use the `/hooks` menu.

The hook's tests (command detection, base choice, file groups, transcript order, and `check()` on a
temporary git repository) run with `python3 -I -m unittest discover -s .claude/hooks -v`, also in the CI.

### Fail-open behaviour and known gaps

The gate is a reminder for an honest session, not a security barrier. It **fails open**: the
hook catches any error, and the settings also run it with `2>/dev/null || true`, so a crash, an
unreadable input or a missing `git` lets the command run, to never block unrelated work (start Claude
Code with `S2A_REVIEW_GATE_DEBUG=1` to see the error on stderr). A command longer than 1 MiB is not
checked. When it cannot list the changed files (no `origin/<base>`,
run `git fetch`), it lets the command run with a warning. Known ways around it:

- edits made outside the Edit and Write tools (`sed -i`, a heredoc written by Bash) or by a subagent
  are not seen, so a review run before them still counts;
- a pull request created by a program other than `gh` (curl to the API, the web page, a script that
  builds the command at run time, such as `$cmd` or a Python `subprocess`), a wrapper script larger
  than 256 KiB or outside the current folder and the project, or one nested more than four levels
  deep, is not detected;
- the other way round, a shell function that only defines `gh pr create` (`f() { gh pr create; }`) is
  checked as if it ran;
- the gate only sees the current session: a review run in an earlier session does not count.

## Reference repositories (`reference-repos.sh`)

A `SessionStart` hook updates `scratch-blocks` and `tools-react-components` (`git pull --ff-only`) each
time a session starts (next to the repository, or in the workspace folder). When one of them got new commits, it tells the session the commit range, so
that the changes are compared with what Scratch2Arduino uses: a fix or a minor update that matters goes
on its own branch, with a pull request to `dev` that waits for the maintainer's go. It is silent when
nothing changed and never fails the session (offline, local changes).

```json
"SessionStart": [
  {
    "hooks": [
      { "type": "command",
        "command": "\"$CLAUDE_PROJECT_DIR\"/.claude/hooks/reference-repos.sh 2>/dev/null || true",
        "timeout": 120,
        "statusMessage": "Mise à jour des dépôts de référence..." }
    ]
  }
]
```

## Rules

`.claude/rules/` holds the coding rules loaded in every session, one folder per topic: `common`
(coding style, git workflow, testing with 80 % coverage and tests first, code review, security,
agents), `cpp`, `typescript`, `react` and `web`. They come from ECC and match the conventions in
[CONTRIBUTING](../CONTRIBUTING.md).

## Known limits

- `skillOverrides` in the settings has no effect on plugin skills (tested with Claude Code 2.1.331):
  a skill set to "off" is still listed and can still be called. Using fewer ECC skills needs a manual
  install of the chosen ones instead of the plugin.
- The review gate is best effort and fails open: see [its known gaps](#fail-open-behaviour-and-known-gaps).
