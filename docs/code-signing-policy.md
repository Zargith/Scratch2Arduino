# Code signing policy

Status: the Windows installer is **not signed yet**. The project applies to the
[SignPath Foundation](https://signpath.org/) for free code signing of open source projects; the steps
are ready in the CI and stay inactive until the project is accepted. This page is the policy that
programme asks for. It will be completed with the attribution line they require once the project is accepted.

## What is signed

Only `Emboite_installer.exe`, built by the CI of this repository
([`.github/workflows/ci.yml`](../.github/workflows/ci.yml), job `windows-installer`) from the source code of
this repository, on a push to the `main` branch, with the signing secret kept in an environment limited to
`main` (see the last section). Nothing is signed from a fork or a developer's computer, and a pull request
never reaches the secret. The installer carries programs published by others (arduino-cli, the Arduino AVR core,
the Visual C++ runtime): they are not changed, and the WebView2 runtime it downloads is only run when
Microsoft signed it.

## Who decides

The project has one maintainer, **Zargith**, who writes and reviews the code, and who is the only one who
approves a release (pull request from `dev` to `main`) and a signing request. Contributors send pull requests
that the maintainer reviews before merging.

Roles: author, reviewer and approver of signing requests: [Zargith](https://github.com/Zargith).

## Privacy

Emboîte does not collect personal data, and the project runs no server. The program, and the Arduino tool it
ships (arduino-cli), contact the network:

- at start-up, to check for a new version (GitHub), which can be turned off in the Settings;
- when looking for connected boards, at start-up and on refresh: the USB identifiers (vendor and product) of a
  device that no installed board package recognises are sent to Arduino, to name it;
- on first use, and when something is missing, to download board and library lists and tools (Arduino, Espressif,
  esp8266.com, GitHub);
- when you ask for it: an update you accept, board packages and libraries you choose or that a project needs.

The Windows installer downloads the WebView2 runtime from Microsoft when the computer lacks it.

## Checking a download

Every file of a release (installer, packages, disk images, `SHA256SUMS.txt`) carries a build provenance
attestation made by the CI, which proves it was built from this repository by this workflow:

```bash
gh attestation verify <file> -R Zargith/Scratch2Arduino
```

The in-app update also checks the installer against `SHA256SUMS.txt` before running it.

## For the maintainer: switching signing on

1. Once SignPath accepts the project, add the secret `SIGNPATH_API_TOKEN` and the variables
   `SIGNPATH_CONNECTOR_URL`, `SIGNPATH_ORGANIZATION_ID`, `SIGNPATH_PROJECT_SLUG` and `SIGNPATH_POLICY_SLUG`
   (repository settings, *Secrets and variables > Actions*).
2. Before signing is on, put the secret in an environment limited to `main` with required reviewers: the
   `HAS_SIGNPATH` condition of `ci.yml` does not stop a pull request of this repository that edits the workflow.
3. The SignPath artifact configuration must unpack `Emboite_installer.exe` at the root of the signed
   archive (the step "Use the signed installer" reads `signed\Emboite_installer.exe`). If a
   certificate (`WINDOWS_CERTIFICATE`) is also set, it is used and SignPath is skipped.
4. Add the attribution SignPath asks for to the README ("Free code signing provided by SignPath.io,
   certificate by SignPath Foundation"), and replace "not signed yet" in the guides.
