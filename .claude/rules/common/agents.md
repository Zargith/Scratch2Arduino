# Agent Orchestration

## Available Agents

ECC agents come either from the `ecc@ecc` plugin (plugin-scoped names, `ecc:<name>`) or from a manual install into `~/.claude/agents/` (bare names, `<name>`). Use the name that matches the install you have; the manual installer strips the `ecc:` prefix from copied files.
They are invoked through the Agent tool with that `subagent_type`:

```text
Agent(subagent_type: "ecc:planner", prompt: "...")
```

| Agent | Purpose | When to Use |
|-------|---------|-------------|
| ecc:planner | Implementation planning | Complex features, refactoring |
| ecc:architect | System design | Architectural decisions |
| ecc:tdd-guide | Test-driven development | New features, bug fixes |
| ecc:code-reviewer | Code review | When the project's CLAUDE.md requires it; otherwise after a significant change |
| ecc:security-reviewer | Security analysis | When the project's CLAUDE.md requires it; otherwise see code-review.md |
| ecc:build-error-resolver | Fix build errors | TypeScript or frontend build fails |
| ecc:cpp-build-resolver | Fix C++ build errors | C++ or CMake build fails |
| ecc:e2e-runner | E2E testing | Critical user flows |
| ecc:refactor-cleaner | Dead code cleanup | Code maintenance |
| ecc:doc-updater | Documentation | Updating docs |
| ecc:rust-reviewer | Rust code review | Rust projects |
| ecc:harmonyos-app-resolver | HarmonyOS app development | HarmonyOS/ArkTS projects |

For the full roster of 69 agents, see `/ecc:ecc-guide`.

## Delegating to subagents

Subagents multiply cost and time: each one re-establishes context, re-explores, and reports back, and you then re-read its report. Delegate rarely and only when the payoff clearly exceeds that overhead. The review agents that a project's CLAUDE.md requires before a PR are the exception: run those.

Use subagents for large tasks that are genuinely independent and parallelizable, such as wide multi-file investigations. Do not use them for work you could finish in a handful of tool calls, or to double-check your own work. If one subagent can do the task, use one. When you launch several for independent work, send them in a single message so they run concurrently, and brief each precisely the first time.

## Delegation Completion Contract

Applies to every agent at every depth (parent, child, grandchild):

1. **Your final message IS the deliverable.** Never end your turn with "waiting for background agents" — a spawned task is not a completed task. Ending your turn while children are running orphans their results (completed children cannot notify a parent whose turn has ended).
2. **If you delegate, you own collection.** Wait for results, integrate them, then return. Fire-and-forget delegation is forbidden.
3. **Decompose only when the work cannot fit in one context.** Do not re-delegate a task already sized for a single agent — depth is an outcome, not a plan.

> Rationale: observed failure mode: research agents spawned children and returned "waiting" as their final answer. All children completed successfully but their results were orphaned.
