# Windows installer

`Emboite_installer.exe` is built with [Inno Setup 6.3 or later](https://jrsoftware.org/isinfo.php) (the CI pins 6.7.1).
The CI first installs a prebuilt Emboîte into a folder, then packs it:

```powershell
cmake -S . -B build-win -DEMBOITE_BUILD_TESTS=OFF -DEMBOITE_FRONTEND_DIST="$PWD\frontend\dist" -DEMBOITE_BUNDLE_ARDUINO_CORES=arduino:avr
cmake --build build-win --config Release --parallel
cmake --install build-win --config Release --prefix installer\windows\prebuilt
cmake -P installer\windows\board-packages.cmake   # the optional board packages become tasks
$version = bash tools/ci/version.sh   # VERSION of CMakeLists.txt, the only place it is written (Git Bash or WSL)
iscc /DAppVersion=$version /DPrebuiltDir="$PWD\installer\windows\prebuilt" installer\windows\emboite.iss
```

Without `/DPrebuiltDir`, the installer can only build from the sources (below). Without `/DAppVersion`, `iscc` stops
with an error: the script has no version of its own, so a local build cannot show an old version in Windows'
installed programs or to the update check (#317).

## What it does

1. asks for its language (French or English: `ShowLanguageDialog=yes`, even on a French or English Windows),
   then for the kind of installation (custom page, remembered for updates as `InstallMode`); when
   Emboîte is already installed, it then says so and updates that installation in place:
   - **simple** (default): the usual folder (`Program Files\Emboite`), no folder page;
   - **advanced**: the folder page (except for an update, which stays in its folder) and the expert option
     below. An installation built from the sources before 1.3.0 counts as advanced. A chosen folder that
     already holds other files gets an `Emboîte` sub-folder (`NextButtonClick`), and a silent install
     with `/DIR=` into such a folder is refused (`PrepareToInstall`): `{app}` is always a folder of its own,
     so `[InstallDelete]` and `[UninstallDelete]` never touch other files (audit #282).

   The tasks page then shows, in this order: "More boards", the expert option (advanced only; its `Check`
   is always true in a silent installation, so `/MERGETASKS=buildfromsource` keeps working) and the desktop
   icon, last;
2. if Emboîte is open, asks to save the project and close it (Retry / Cancel) - the same before
   uninstalling; the program declares the `Scratch2ArduinoRunning` mutex, older versions are found by their
   process name;
3. **prebuilt (default)**: copies the programs into `<install dir>\bin` - `Emboite.exe`, `emboite-cli.exe`,
   the Visual C++ runtime DLLs, the block editor, `arduino-cli.exe` and `arduino-seed` (the Arduino AVR core:
   Uno, Nano, Mega). Nothing is compiled, and nothing is downloaded, except the WebView2 runtime (its installer is run only when signed by Microsoft Corporation) on a Windows
   that does not have it (Microsoft's bootstrapper). The sources and build tree of an installation built
   before from the sources are removed;
4. **"Build Emboîte on this computer" (expert option, unchecked, advanced mode only)**: unpacks the sources into
   `<install dir>\staging` and runs [`build-and-install.ps1`](build-and-install.ps1) without a console
   window. Its output is shown in the installer window, under the progress bar (the current step above it);
   the log can be scrolled back while it runs, and **Cancel** stops the build and the programs it started.
   The script
   - installs only the missing prerequisites with `winget` (CMake, the Visual Studio 2022 Build Tools C++
     compiler and Windows SDK, the WebView2 runtime) - those already present are kept;
   - copies into `<install dir>\src` only the source files whose content changed;
   - runs CMake configure, build and install, reusing the build tree kept in `<install dir>\build`, so an
     update recompiles only what changed (if that tree cannot be reused, it rebuilds everything); the
     Arduino AVR core is bundled as in the prebuilt installation (`EMBOITE_BUNDLE_ARDUINO_CORES=arduino:avr`)
     and the previous `bin\arduino-seed` is replaced as a whole;
   - a failed build stops the installation like a cancel (nothing is registered, a silent install exits
     with an error code) instead of a message box after which setup carried on;
   - removes the files of the previous version that are no longer installed;
5. **"More boards"** (tasks page, unchecked): one task per optional board package of
   [`resources/board-packages.json`](../../resources/board-packages.json) (Nano Every, Uno R4, Raspberry Pi Pico, ESP32, ESP8266), with its size to
   download and on the disk in a column on the right (`ItemSubItem`), and above the list the total of the
   ticked packages with the free room of the disk (a warning when it is not enough). The tasks are written by [`board-packages.cmake`](board-packages.cmake) into
   `board-*.isi` (not in git; without them the installer has no board tasks). At the end of the installation,
   the ticked packages are downloaded with `emboite-cli board install`, shown in the window like the build, with a
   **Cancel** that only stops the download (Emboîte stays installed); a failure (no internet) only
   says that they can be installed later in the Settings. What `emboite-cli` printed is copied to the setup log
   (`/LOG=<file>`; the CI keeps it), lines starting with `emboite-cli: `. The download runs with `ExecAsOriginalUser`: the
   installer is elevated, the packages go in the `%LOCALAPPDATA%` of the user who started it. When another
   administrator typed the password, `{localappdata}` is that administrator's folder: the installer asks the
   user's folder to a small PowerShell run as the user (written to a file with a random name in
   `ProgramData\Emboite\setup`), to grey the packages that user already has and to show the free
   room of the right disk (asked once, when the tasks page or the download first needs it). The download's
   PID, exit code and output are written in that user's `%LOCALAPPDATA%\Emboite\setup` (created by
   the user's process, not by the elevated installer), with the random name of Setup's temporary folder in
   their names, and **Cancel** runs
   `taskkill` as that user: another account cannot plant a PID that the elevated installer would stop
   (audit #205). The source build's PID and exit files are in Setup's own temporary folder for the same
   reason (the advanced mode may install into a folder other accounts can write to). Packages already
   installed (an update, or installed from the application) show "(already installed)", ticked and greyed, and
   are not downloaded again. Inno Setup rebuilds the tasks list each time the page is shown, so the sizes
   and the greyed packages are set again in `CurPageChanged`. Unticking a package does not remove it: that is done in the Settings of
   Emboîte or with `emboite-cli board remove`;
6. creates the Start-menu (and optional desktop) shortcuts, opens `.emboite` projects with Emboîte
   (double-click, or a file dropped on the icon), and an uninstaller. The uninstaller removes only what
   Emboîte creates (`bin`, `src`, `build`, `tools`, logs...) and the folder itself when it is then
   empty (`[UninstallDelete]`); it deletes the settings file of the account that runs it
   (`%APPDATA%\Emboite\settings.json`, not the projects or the saved blocks); then it asks, default no, whether to remove the downloaded boards
   (`%LOCALAPPDATA%\Emboite\arduino`, `CurUninstallStepChanged`; a silent uninstall keeps them, audit #313; the folder is the one of the account that runs the uninstaller, shown in the question). The installation folder never holds other files (see the
   advanced mode above); `[InstallDelete]` only cleans an earlier installation (`OverPreviousInstall`).

Silent installation (a classroom deployment, for example): `Emboite_installer.exe /VERYSILENT /SUPPRESSMSGBOXES`;
add `/MERGETASKS=buildfromsource` to build from the sources, `/MERGETASKS=board_esp32,board_esp8266` to
download board packages (task `board_<package id>`, `-` replaced by `_`). The choice is remembered: an installation built
from the sources is built again on update (uncheck the option, choose the simple installation, or
`/MERGETASKS=!buildfromsource`, to go back to the prebuilt one). Installations made before 1.2.0 become prebuilt.

## The shipped Arduino AVR core

With `-DEMBOITE_BUNDLE_ARDUINO_CORES=arduino:avr`, the build runs the bundled arduino-cli once to download the core
(the `version` of the package in `resources/board-packages.json`: the build fails if another one gets installed)
and its tools, and installs their archives and the board indexes in `arduino-seed`, next to `arduino-cli.exe`
([`cmake/EmboiteArduinoSeed.cmake`](../../cmake/EmboiteArduinoSeed.cmake)). The first time a board needs the core,
Emboîte copies them into the user's private arduino-cli folders and installs that exact version without
the internet (`ArduinoCli::installPlatform`, `core/src/arduino_cli.cpp`). The other boards (Nano Every, Uno R4, Pico, ESP32, ESP8266)
are optional packages, downloaded only when asked for (above, or in the application).

## Building from the sources without the installer

The build log is written to `<install dir>\install-log.txt`. The script also works from a source checkout:

```powershell
powershell -ExecutionPolicy Bypass -File installer\windows\build-and-install.ps1 -InstallDir "$env:LOCALAPPDATA\Emboite"
```

Options: `-NoDeps` (never install prerequisites), `-CleanBuild` (full rebuild), `-Language english`,
`-StagingDir <folder>` (sync these sources into `-SourceDir` first). The installer also passes `-PidFile`,
`-DisplayFile` and `-ExitFile`: it runs the script without waiting for it, so that its window keeps responding
(Inno Setup's `Exec` and `ExecAndLogOutput` stop handling the window until the program ends), watches the
process, shows the lines of the display file and stops the process tree on Cancel. The CI runs the build
from the sources with the window shown and fails if it stops responding.

## Windows SmartScreen and antivirus warnings

An unsigned installer downloaded from the internet is shown by Windows as coming from an *unknown
publisher* ("Windows protected your PC"), and some antivirus programs are wary of an installer that runs
PowerShell and installs other programs. The cure is to **sign** it with a code signing certificate:

- **Azure Trusted Signing** (Microsoft, a few euros per month) or an **OV** certificate from a certificate
  authority: SmartScreen trusts the publisher once enough people have installed signed versions;
- an **EV** certificate (more expensive, hardware token or cloud HSM): trusted at once.

The **SignPath Foundation** signs open source projects for free: the CI has the steps ready (secret
`SIGNPATH_API_TOKEN` and variables `SIGNPATH_*`, see [`docs/code-signing-policy.md`](../../docs/code-signing-policy.md)),
inactive until the project is accepted. The CI also signs `Emboite_installer.exe` when the repository has the secrets `WINDOWS_CERTIFICATE`
(the `.pfx` file in base64: `[Convert]::ToBase64String([IO.File]::ReadAllBytes("cert.pfx"))`) and
`WINDOWS_CERTIFICATE_PASSWORD`. Without them the installer stays unsigned. A false positive can also be
reported to Microsoft at <https://www.microsoft.com/wdsi/filesubmission>.
