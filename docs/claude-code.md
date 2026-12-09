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
    │   └── reference-repos.sh   updates scratch-blocks and tools-react-components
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
| `graphify` | skill (user) | session model | session tools, subagents | To understand the project: built once, queried, refreshed after merges |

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
- **Comes from**: the `graphify` skill installed in the maintainer's user configuration
  (`~/.claude/skills/graphify`, Python package `graphifyy`), not from the ECC plugin. It needs no API
  key: code is read by a parser, documentation by subagents of the session.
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

## Review gate (`review-gate.py`)

A `PreToolUse` hook on Bash refuses `gh pr create` while a review required by the changed files has not
run in the session. Configuration in `.claude/settings.json`:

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

1. It only acts on a real `gh pr create` (text in quotes, such as a commit message, is ignored).
2. It finds the repository and the base branch (`--base`, `-B`, or the default branch), then lists
   the changed files with `git diff --name-only origin/<base>...HEAD`.
3. It works out the required reviews:

   | Changed files | Required |
   |---------------|----------|
   | C++ under `core/`, `apps/`, `firmware/` | `ecc:cpp-reviewer` |
   | `.ts`, `.tsx`, `.js`, `.jsx` under `frontend/` | `ecc:typescript-reviewer` |
   | `resources/i18n/`, `blocks/`, `frontend/src/i18n.ts` | `ecc:i18n-sync` |
   | any of the above, and no `*.md` or `docs/` file | `ecc:doc-updater` |
   | pull request to `main` | `ecc:security-reviewer` only |

4. A review counts as done when the session transcript holds an Agent call with that `subagent_type`
   (or a Skill call, for `ecc:i18n-sync`).
5. Otherwise it denies the command and names the missing reviews and why.

To turn it off for a session, start Claude Code with `S2A_REVIEW_GATE=off`, or use the `/hooks` menu.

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
- The gate only sees the current session: a review run in an earlier session does not count.
