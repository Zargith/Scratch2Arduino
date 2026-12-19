# Retrospective, December 2026

Made on 2026-12-19 with the `ponytail` skill ([Claude Code setup](claude-code.md)): what is bigger,
heavier or more repeated than the project needs, and what the backlog still holds. It only reads the
repository, GitHub issues and pull requests (265 pull requests, no open one, 42 open issues). Nothing
was run on a board, and the private security advisory was not read.

## State in numbers

| Area | Lines |
|------|-------|
| `core/` (C++, tests included) | 42 900 |
| `frontend/src/` | 20 800 |
| `docs/` | 8 000 |
| `tools/` | 3 200 |
| `apps/` | 2 900 |
| `installer/` | 1 800 |
| `firmware/` | 1 400 |
| `.github/` | 1 400 |

- Last release: v1.3.4 on 2026-11-20. `dev` is 327 commits ahead of `main`: about 40 fixes are not
  released, among them data-loss fixes (installer folders #282, My blocks #305, durable save #296).
- Audit of 2026-12-09 (#332): 50 issues, 16 closed or fixed since, 540 tests in the core, core lines
  covered 90%, branches 55%, `bridge.cpp` 23%.

## What ponytail finds

1. **Done work still shown as open.** Merging into `dev` does not close issues (GitHub only does it on
   the default branch). Fixed and merged, still open: #298 (#360), #305 (#356), #306 (#355), #310
   (#358), #315 (#354), #316 (#359), #317 (#357), #318 (#361), #366 (#367). The checklist of #332 is
   behind by the same amount. Cost: the backlog looks 20% bigger than it is, and the next session
   re-reads issues that are finished.
2. **Nothing released for a month.** The risk is not code, it is that the fixes users asked for (#282,
   #305) are not in any installer. A release pull request `dev` to `main` needs
   `ecc:security-reviewer` first.
3. **Large files, no pressure to split them.** Over the 800 lines ceiling: `core/src/live.cpp` 2386,
   `convert.cpp` 1947, `bridge.cpp` 1853, `App.tsx` 1788 (after the split of #269), `codegen.cpp`
   1523, `tools/s2a-cli/main.cpp` 1268, `wiring_svg.cpp` 1151. The graph shows `Interpreter` (203
   edges) as the biggest hub. A split with no behaviour change is the first thing to skip: do it only
   inside a pull request that already changes the file (the Live issues #284 to #288 all touch
   `live.cpp`).
4. **The documentation rule is the biggest source of churn.** In 30 days `docs/developer-guide.md`
   changed 71 times, the two guides 45 and 46, the README 25. Every fix touches all of them, in two
   languages. Not changed here (it is a decision of the project, "update all docs"), but it is the
   cheapest saving available: see question 2.
5. **The review gate is a project of its own.** `review-gate.py` (627 lines) + `shellsplit.py` + tests,
   for a best effort guard, with 8 findings (#318) and 3 pull requests of maintenance. It works now:
   freeze it, no new feature.
6. **CI is heavy.** `ci.yml` has 1049 lines and 13 jobs. Advisory jobs (Fedora, openSUSE, Arch,
   install scripts) caused most of the outages: apt mirror stalls (the 1.3.0 release timed out), brew
   hang (#352 merged with a red job). Whether those jobs block a merge or a release was not checked.
7. **Nothing built only for classrooms.** The only matches of "classroom" in the code are in
   `arduino_cli.cpp` and its fixtures, in line with "not for classrooms".
8. **Tests are the real gap, not features.** The two high issues left are tests (#326 bridge, #328
   core). No feature is planned, so this is where the next hours pay.

## Backlog against pull requests

| Issue | Pull requests | Verdict |
|-------|---------------|---------|
| #298 #305 #306 #310 #315 #316 #317 #318 #366 | #360 #356 #355 #358 #354 #359 #357 #361 #367 | Done, close with a comment |
| #302 | #347 | Partial: update index, name lookup, thumbnails done; error mapping left |
| #303 | #348 | Partial: details logged and language followed; the rest of the error text left |
| #304 | #350 | Partial: URL open and settings save done; recent projects left |
| #326 | #338 | Partial: unreadable request done; table-driven calls, update and board package paths left |
| #289 #296 #297 #300 #319 #323 #324 #327 | closed | Nothing to do |
| #364 #365 #299 | none | Probably one root cause (install feedback and state of a board package): read the three before splitting |
| #362 | none | Follow-up of #298 (Live firmware flash does not reserve its port), small |

The "left" parts of #302 to #304 and #326 come from the titles of the pull requests ("part of"), not
from reading the diffs: check each issue body before the next pull request.

## Proposed order

Not applied on GitHub: it needs your agreement (question 1).

1. **Release**: close the nine finished issues, cut the release (security review first).
2. **Reports from real installs**: #364, #365 with #299. They are what a user sees first.
3. **Live correctness and crashes**: #286 (an exception closes the app), #287 (Stop can hang), #284,
   #285, #293 (the cause of a failed firmware upload is lost).
4. **Shared project safety**: #312 (code in a shared project runs without notice), #311 (no navigation
   filter), #314 (signing secrets on pull request runs). The four private findings of the advisory
   belong here too.
5. **Tests**: #326 (rest), #328, then #320 to #322 (editor robustness).
6. **Accessibility** #325: ponytail never cuts it, even though no classroom is targeted.
7. **Low**: #288, #290 to #292, #294, #295, #301, #307 to #309, #313, #362, leftovers of #302 to #304.

## Questions left open

1. Close the nine finished issues and tick them in #332? (Outward facing, so not done.)
2. Keep "update all docs" on every fix, or only where the change is described (README and guides only
   for visible behaviour, `developer-guide.md` and `roadmap.md` otherwise)?
3. Is the private advisory (four findings near the board or in a shared `.s2a`) fixed in `dev`? It was
   not read here.
4. Do the advisory CI jobs of point 6 block a release, and should they?

## Not checked

Behaviour on real hardware, the content of issues #364, #365 and #299 (titles only), whether the
private advisory is fixed, and which CI jobs are required by branch protection.
