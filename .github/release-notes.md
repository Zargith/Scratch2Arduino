## Scratch2Arduino devient Emboîte / Scratch2Arduino is now Emboîte

🇫🇷 Si tu utilisais Scratch2Arduino :
- installer Emboîte remplace l'ancienne version. **Sur macOS avec le `.dmg`, supprime toi-même l'ancienne application Scratch2Arduino** (l'ancienne version annonce à tort que la nouvelle la remplace) ;
- tes réglages, projets récents, blocs enregistrés et cartes déjà téléchargées sont repris ;
- tes anciens projets (`.s2a`) et blocs exportés (`.s2ablocks`) s'ouvrent toujours ; les enregistrements créent des fichiers `.emboite` sans modifier les anciens ;
- mode Live : branche chaque carte en USB une fois pour mettre à jour son petit programme. Les cartes sans fil s'appellent ensuite `Emboite-xxxx` : cherche-les de nouveau.

🇬🇧 If you used Scratch2Arduino:
- installing Emboîte replaces the old version. **On macOS with the `.dmg`, delete the old Scratch2Arduino application yourself** (the old version wrongly says the new one replaces it);
- your settings, recent projects, saved blocks and the boards already downloaded are kept;
- your old projects (`.s2a`) and exported blocks (`.s2ablocks`) still open; saving creates `.emboite` files and leaves the old ones unchanged;
- Live mode: plug each board in with USB once to update its small program. Wireless boards are then named `Emboite-xxxx`: search for them again.

## Installer / Install

**Windows :**

🇫🇷 Télécharge `Emboite_installer.exe` ci-dessous et lance-le.\
🇬🇧 Download `Emboite_installer.exe` below and run it.

**macOS :**

🇫🇷 Puce Apple (M1 à M4) : télécharge `Emboite-{VERSION}-macos-arm64.dmg` ; processeur Intel : `Emboite-{VERSION}-macos-x86_64.dmg` (menu Pomme > *À propos de ce Mac*). Ouvre-le et glisse Emboîte dans Applications. Au premier lancement : *Réglages Système > Confidentialité et sécurité > Ouvrir quand même* (l'application n'est pas encore signée par Apple). Sur puce Apple, Emboîte propose d'installer Rosetta, nécessaire aux compilateurs des cartes.\
🇬🇧 Apple chip (M1 to M4): download `Emboite-{VERSION}-macos-arm64.dmg`; Intel processor: `Emboite-{VERSION}-macos-x86_64.dmg` (Apple menu > *About This Mac*). Open it and drag Emboîte to Applications. The first time: *System Settings > Privacy & Security > Open Anyway* (the application is not signed by Apple yet). On an Apple chip, Emboîte offers to install Rosetta, needed by the board compilers.

**Linux (Ubuntu 24.04+, Debian 13, Mint 22) :**

🇫🇷 Télécharge `emboite_{VERSION}_amd64.deb`, puis dans son dossier lance `sudo apt install ./emboite_{VERSION}_amd64.deb`.\
🇬🇧 Download `emboite_{VERSION}_amd64.deb`, then in its folder run `sudo apt install ./emboite_{VERSION}_amd64.deb`.

**Linux (Fedora 44+, openSUSE Tumbleweed) :**

🇫🇷 Télécharge `emboite-{VERSION}-1.x86_64.rpm`, puis lance `sudo dnf install ./emboite-{VERSION}-1.x86_64.rpm`.\
🇬🇧 Download `emboite-{VERSION}-1.x86_64.rpm`, then run `sudo dnf install ./emboite-{VERSION}-1.x86_64.rpm`.

**Autres systèmes / Other systems (Arch, Raspberry Pi...) :**

🇫🇷 Télécharge *Source code* (zip ou tar.gz) ci-dessous et décompresse-le, puis dans ce dossier lance `./Emboite_installer.sh` (ou `./Emboite_installer.sh --user` pour ton compte seulement).\
🇬🇧 Download *Source code* (zip or tar.gz) below and unpack it, then in that folder run `./Emboite_installer.sh` (or `--user` for your account only).

**`emboite-frontend-{VERSION}.zip` :**

🇫🇷 Utilisé automatiquement par l'installation depuis les sources, inutile de le télécharger.\
🇬🇧 Used automatically by the installation from the sources, no need to download it.

**Guide :**

🇫🇷 [Guide en français](https://github.com/Zargith/Scratch2Arduino/blob/v{VERSION}/docs/fr/guide.md) (installation détaillée : partie 1)\
🇬🇧 [English guide](https://github.com/Zargith/Scratch2Arduino/blob/v{VERSION}/docs/en/guide.md) (detailed installation: part 1)

