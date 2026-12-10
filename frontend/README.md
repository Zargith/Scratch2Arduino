# frontend (block editor)

The block editor shown inside the application: a React and TypeScript app that embeds scratch-blocks
(Blockly), the Scratch2Arduino dialogs, the simulator and the code views. It is built with Vite into one
offline `index.html`, which the webview host (`apps/webview`) loads from its own resources. The editor
never talks to the network: all the work is done by the C++ program through the bridge
(`window.s2a_*` calls, typed in `src/bridge.ts`).

For the flows (Check, Upload, Live) and the bridge threads see
[docs/architecture.md](../docs/architecture.md#11-the-editor-frontend). For the recipes (add a block,
translate, add an example) see [docs/developer-guide.md](../docs/developer-guide.md).

## Layout

| Path | Role |
|---|---|
| `src/main.tsx`, `src/App.tsx` | entry point, layout, toolbar and dialogs |
| `src/bridge.ts`, `src/payloads.ts` | the only door to the host: typed `s2a_*` calls, and the check of the answers |
| `src/hooks/` | `useProjectIO` (open, save), `useAutosave` (copy every 15 s), `useLiveSession` (Live, step by step), `useUpdater` |
| `src/blocks/` | Blockly block definitions (`definitions.ts`), My blocks functions (`functions.ts`), My code blocks |
| `src/project/convert.ts` | the Blockly workspace to `project.json`, and back |
| `src/catalog.ts` | loads `../../blocks/catalog/*.json` and `../../resources/boards/*.json` (Vite `import.meta.glob`) |
| `src/Editor.tsx`, `CodeView.tsx`, `CodeEditor.tsx` | the block workspace and the text views (CodeMirror) |
| `src/KeyboardHelp.tsx`, `src/blocklyShared.ts` | keyboard navigation in the blocks (`@blockly/keyboard-navigation`, pointed at scratch-blocks' own Blockly by a Vite alias) and its fr/en keys help |
| `src/Simulator.tsx`, `SimBoard.tsx`, `LiveWiring.tsx`, `ProjectWiring.tsx` | virtual board, Live and project wiring views |
| `src/Gallery.tsx`, `Tutorials.tsx`, `tour/` | example gallery, tutorials, first-run tour |
| `src/docs.ts` | renders `docs/fr` and `docs/en` (Markdown, no Mermaid) |
| `src/csp.ts` | the Content-Security-Policy of the page |
| `src/i18n.ts`, `src/theme/` | fr and en texts; the Mantine theme (`theme/`) |

Tests sit next to the file they test (`*.test.ts`, `*.test.tsx`). `App.flows.test.tsx` runs the whole
editor against a fake host.

## Commands

The versions come from `package.json` (`packageManager` is pnpm 10). The CMake build of the application
runs these itself when pnpm is found (`cmake/S2AFrontend.cmake`); otherwise it uses a prebuilt archive.

```bash
cd frontend
pnpm install
pnpm dev        # Vite dev server (outside the application, the host calls are missing)
pnpm test       # vitest run (jsdom)
pnpm typecheck  # tsc --noEmit
pnpm lint       # eslint --max-warnings 0 .
pnpm build      # tsc --noEmit && vite build, output in dist/
```

The CI job `frontend` runs the type check, the lint, the unit tests and the build (see the CI list in
[docs/architecture.md](../docs/architecture.md#14-ci-and-releases)).

## Rules that matter here

- Only `src/bridge.ts` calls `window.s2a_*`. A test checks that every function it declares is bound in
  the C++ bridge (`apps/webview/bridge/tests/test_bridge.cpp`).
- The editor does not show errors while the child builds blocks: problems come back from Check with
  block ids, and the editor highlights those blocks.
- Visible texts are kept in French and English together (see `src/i18n.ts` and the translation
  recipe in the developer guide).
