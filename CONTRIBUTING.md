# Contributing to Scratch2Arduino

Thanks for helping! Every phase of the [roadmap](docs/roadmap.md) is done: help is most welcome on testing with
real boards and components, workshops, translations and new examples (see its "Remaining work").

The [developer guide](docs/developer-guide.md) explains the architecture and gives step-by-step
recipes (add a block, a component, a board, a translation, an example, a tutorial).
[Architecture](docs/architecture.md) draws it: the parts, folders, core modules, main classes and the
order of the calls on Check, Upload and Live.

## Ways to help

- **Bug reports and feature ideas**: open an issue with the *Report a problem* or *Suggest an idea* form
  (`.github/ISSUE_TEMPLATE/`). In the editor, *Settings > Report a problem* (and the crash screen) opens a new issue
  holding the same report template as text (GitHub only reads issue forms from the default branch), already
  filled with the version, OS, board and, after a crash, the error (`frontend/src/report.ts`).
- **Translations**: the interface is French first, English second; other languages are welcome.
- **Example projects and tutorials**: especially for classrooms and workshops.
- **Code**: pick an item of the roadmap's remaining work or an open issue and open a pull request.

## Development setup

```bash
cmake --preset debug           # the application (needs WebKitGTK 4.1 on Linux)
cmake --build --preset debug
ctest --preset debug

cmake --preset core-only       # core library and tests only, no GUI dependencies
cmake --build --preset core-only && ctest --preset core-only
```

`./Scratch2Arduino_installer.sh --help` and `make help` list the other options.

With [Claude Code](https://code.claude.com/docs), start it at the root of the repository: `.claude/`
brings the review agents, the hooks and the rules the project uses
([Claude Code setup](docs/claude-code.md)).

## Conventions

- C++17, formatted with the repository's `.clang-format`; `.clang-tidy` describes the static checks, and CI
  fails on compiler warnings and on the bug-finding checks of `tools/ci/clang-tidy-gate.yml`.
- Frontend: `pnpm lint` (ESLint with the React hooks rules) must pass, like `pnpm typecheck` and `pnpm test`.
- Code, comments, commit messages and developer docs in English; user-facing strings in French **and** English.
- The editor must never raise errors while the user is building a project: validation happens on Build/Run only,
  with friendly messages.
- Put logic in `core/` (tested without a GUI), keep `apps/webview` and `frontend/` thin.
- Add or update unit tests (GoogleTest, `core/tests/`) with every core change.
- New blocks: see [docs/block-catalog.md](docs/block-catalog.md). New interface texts go in both
  `resources/i18n/fr.json` and `resources/i18n/en.json` (a test fails if a key is missing in one of them).

## Branches

- `main`: stable states only, updated from `dev`.
- `dev`: integration branch; open pull requests against it.
- One branch per change: `feature/...`, `fix/...`, `docs/...`, `ci/...`, merged into `dev`.
- `dev` is merged into `main` when its CI is green, for each release.

## CI dependencies

The GitHub Actions of `.github/workflows/ci.yml` are pinned by commit SHA (the tag in a comment), and
Dependabot proposes their updates to `dev` once a month. Downloaded sources (FetchContent) carry a
SHA-256 hash. The workflow is read-only by default; only the release job may write.
The distribution images of the package and dependency tests (`fedora:44`, `fedora:latest`,
`opensuse/tumbleweed`, `archlinux:latest`) are not pinned by digest: they follow the distributions on
purpose, so a package renamed there shows in the CI before it reaches a user. `fedora:44`, the oldest
Fedora still supported, fails the CI when broken; the rolling images (`opensuse/tumbleweed` in `rpm-install`,
the `install-deps` job) are advisory. The `release` job waits for none of the install jobs (`rpm-install`,
`install-scripts`, `install-deps`), only for the build, data, sanitizers, coverage, clang-tidy, frontend and Windows
installer jobs. When that Fedora reaches its end of life, move the job and the docs
to the next one.

## Releases

Every push to `main` whose CI passes publishes the GitHub release `vX.Y.Z`, where `X.Y.Z` is the
`VERSION` of `CMakeLists.txt`, with `Scratch2Arduino_installer.exe` attached (0.x versions are marked as pre-releases).
If that tag already exists nothing is published: bump `VERSION` on `dev` before merging into `main` (the
"Version bumped" job fails a pull request to `main` whose `VERSION` is not above the last release). The
release is created as a draft, every file is uploaded (with `SHA256SUMS.txt` and a build provenance
attestation, `gh attestation verify <file> -R Zargith/Scratch2Arduino`), then it is published; a run
on `main` is never cancelled by a newer push, and a draft left by a stopped run is replaced.
`VERSION` in the `project()` call of `CMakeLists.txt` is the only place the version is written: CMake passes it
to the code, the packages and the macOS bundle, and every CI step that needs it (the "Version bumped" job, the
Windows installer, the release) reads it with `tools/ci/version.sh`, which fails when it finds no `X.Y.Z` there
(#317). `installer/windows/scratch2arduino.iss` has no version of its own and stops without `/DAppVersion`;
`tools/ci/version.sh --check` (run by the `data` CI job) fails if a copy comes back in the `.iss`, the installer
README or `frontend/package.json` (kept at `0.0.0`).
Version numbers follow semantic versioning from 0.10.0 on: a release holding only fixes bumps the patch
number (0.10.1, 0.10.2... as many as needed), a release with new features bumps the minor number (0.11.0).
- Commit messages follow [Conventional Commits](https://www.conventionalcommits.org/) (`feat:`, `fix:`, `docs:`...).

## License

By contributing, you agree that your contributions are licensed under the [MIT License](LICENSE).
