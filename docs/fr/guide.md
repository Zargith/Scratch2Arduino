# Guide d'utilisation d'Emboîte

Emboîte permet de programmer une carte Arduino (ou ESP32) avec des blocs, comme dans Scratch :
tu assembles les blocs, et la carte allume des LED, fait tourner des moteurs, lit des capteurs...
Ce guide présente tout le logiciel. Pour apprendre pas à pas, suis plutôt les
[tutoriels](README.md#tutoriels), en commençant par le [Clignotant](tutorials/01-blink.md). Ils sont aussi
dans le logiciel : bouton **Tutoriels et aide** (le chapeau de diplômé), à côté du moniteur série.

Pour un tout premier essai, sans matériel, ce même panneau propose le **tutoriel interactif "Ma sonnette"** :
un cadre te guide étape par étape (blocs, schéma de câblage, carte virtuelle, un peu de code C++ traduit en
Python) et voit tout seul quand chaque étape est faite. Dès que tu cliques sur *Suivant*, les blocs de
l'étape réussie sont verrouillés : impossible de les déplacer, de les jeter ou de les changer par erreur, et
les étapes suivantes restent faisables. *Précédent* les déverrouille, et tout est déverrouillé quand le
tutoriel est fermé. *Échap* réduit le cadre (un lecteur d'écran lit chaque nouvelle étape).

![Le tutoriel interactif "Ma sonnette" : un cadre en haut à droite affiche l'étape 2 sur 16, entoure la famille Événements dans la palette et indique que l'étape est réussie](../images/fr/interactive-tutorial.png)

*To read it in English, change the language in the settings.*

## Sommaire

1. [Installer Emboîte](#1-installer-emboîte)
2. [Brancher la carte](#2-brancher-la-carte)
3. [La fenêtre](#3-la-fenêtre)
4. [Construire un programme avec des blocs](#4-construire-un-programme-avec-des-blocs)
5. [Les familles de blocs](#5-les-familles-de-blocs)
6. [Vérifier et téléverser](#6-vérifier-et-téléverser)
7. [Le mode Live](#7-le-mode-live)
8. [Le moniteur série](#8-le-moniteur-série)
9. [Le schéma de câblage](#9-le-schéma-de-câblage)
10. [Variables, fonctions et "Mes blocs"](#10-variables-fonctions-et-mes-blocs)
11. [Écrire du code : "Mon code"](#11-écrire-du-code--mon-code)
12. [Projets : enregistrer, ouvrir, partager](#12-projets--enregistrer-ouvrir-partager)
13. [Sans fil : Wi-Fi et Bluetooth (ESP32, ESP8266)](#13-sans-fil--wi-fi-et-bluetooth-esp32-esp8266)
14. [Raccourcis clavier](#14-raccourcis-clavier)
15. [En cas de problème](#15-en-cas-de-problème)

## 1. Installer Emboîte

Tout se télécharge sur la page [*Releases*](https://github.com/Zargith/Scratch2Arduino/releases) du projet,
dans la partie *Assets* de la dernière version.

### Windows (10 ou 11)

1. Télécharge `Emboite_installer.exe` et lance-le.
2. Si Windows affiche "Windows a protégé votre ordinateur", clique sur *Informations complémentaires* puis
   *Exécuter quand même* (le programme n'est pas encore signé).
3. Choisis la langue de l'installeur (français ou anglais), puis le type d'installation : **simple**
   (conseillée : le dossier habituel, rien d'autre à choisir) ou **avancée** (choix du dossier, et option pour
   experts pour compiler Emboîte sur l'ordinateur). Une mise à jour propose le type choisi la dernière fois.
   Emboîte démarre dans la langue de l'installeur ; elle se change ensuite dans les *Paramètres*.
   Si le dossier choisi contient déjà d'autres fichiers, Emboîte s'installe dans un sous-dossier
   `Emboite`, pour ne jamais toucher à ces fichiers.

   ![La première fenêtre de l'installeur : choix de la langue, Français sélectionné](../images/fr/installer-language.png)

   ![La page Type d'installation : installation simple (conseillée) ou avancée](../images/fr/installer-type.png)

4. L'installeur copie Emboîte, prêt à l'emploi, avec un raccourci sur le bureau et dans le menu
   Démarrer. Cela prend environ une minute, sans Internet (sauf sur un ancien Windows 10 sans Microsoft
   WebView2, qu'il installe alors). Les outils pour Uno, Nano et Mega sont inclus : rien à télécharger non
   plus au premier téléversement, pratique pour toute une classe sur le même wifi.
5. La page des tâches montre, de haut en bas : *Cartes supplémentaires*, les paquets de cartes facultatifs
   (Nano Every, Uno R4, Raspberry Pi Pico, ESP32, ESP8266) avec leur taille à télécharger et sur le disque dans
   une colonne à droite ; au-dessus de la liste, le total des cartes cochées et la place libre sur le disque. Les
   cartes cochées sont téléchargées à la fin de l'installation (il faut Internet). Lors d'une mise à jour, les
   paquets déjà installés sont marqués "déjà installées" et grisés. Tu peux aussi les installer plus tard dans
   Emboîte (voir [Les outils des cartes](#les-outils-des-cartes)). Ensuite, en mode avancé seulement,
   l'option pour experts qui compile Emboîte sur l'ordinateur, et en dernier l'icône sur le bureau.

   ![La page Tâches supplémentaires : les cartes supplémentaires à cocher avec leur taille à télécharger et sur le disque, puis la case Créer une icône sur le Bureau](../images/fr/installer-tasks.png)

   ![La page Prêt à installer : le dossier de destination et les tâches choisies, avant de cliquer sur Installer](../images/fr/installer-ready.png)

6. La dernière page a une case **Exécuter Emboîte** cochée : clique sur *Terminer* et Emboîte s'ouvre.

   ![La dernière page de l'installeur : la case Exécuter Emboîte est cochée, avant de cliquer sur Terminer](../images/fr/installer-finish.png)

Pour désinstaller : *Paramètres > Applications*, Emboîte, *Désinstaller*. Seuls les fichiers
d'Emboîte sont supprimés : si tu l'as installé dans un dossier qui contenait d'autres fichiers,
ils restent.
Le désinstalleur te demande ensuite s'il doit aussi supprimer les cartes et bibliothèques téléchargées pour toi
(plusieurs Go possibles, ESP32 environ 8 Go) : la réponse par défaut est non, et une désinstallation silencieuse
les garde. Tes réglages (langue, apparence, mises à jour) sont effacés ; tes projets et *Mes blocs* restent.

### macOS

1. Télécharge le `.dmg` de ton Mac et ouvre-le (menu Pomme > *À propos de ce Mac* indique la puce ou le processeur) :
   - puce Apple (M1, M2, M3, M4...) : `Emboite-<version>-macos-arm64.dmg` ;
   - processeur Intel : `Emboite-<version>-macos-x86_64.dmg`.
2. Glisse **Emboîte** sur le dossier **Applications**, puis éjecte le disque.
3. Au premier lancement, macOS dit que l'application vient d'un "développeur non identifié" (elle n'est pas
   encore signée par Apple) :
   - macOS 15 (Sequoia) et plus récent : ouvre *Réglages Système > Confidentialité et sécurité*, descends
     jusqu'au message sur Emboîte et clique sur *Ouvrir quand même*, puis confirme ;
   - macOS 14 et plus ancien : fais un clic droit (ou Ctrl + clic) sur Emboîte dans Applications,
     choisis *Ouvrir*, puis *Ouvrir* dans la fenêtre qui s'affiche.

   Cela ne se fait qu'une fois. Si macOS dit que l'application est "endommagée", tape dans le Terminal :
   `xattr -dr com.apple.quarantine /Applications/Emboite.app`
4. Les cartes Arduino d'origine sont reconnues directement. Pour une carte avec une puce CH340 (beaucoup de
   Nano et d'ESP32 bon marché), installe le pilote du fabricant si la carte n'apparaît pas dans les ports.
5. Sur un Mac à puce Apple, les compilateurs des cartes (faits par Arduino pour les Mac Intel, comme pour
   l'Arduino IDE) ont besoin de **Rosetta**, un composant d'Apple. S'il manque, Emboîte le dit au
   démarrage et propose un bouton **Installer Rosetta** : macOS demande ton mot de passe, puis le télécharge
   depuis Apple (il faut Internet, une seule fois). Dans le Terminal, c'est :
   `softwareupdate --install-rosetta --agree-to-license`.

Pour désinstaller : glisse Emboîte d'Applications vers la Corbeille.

### Linux

**Ubuntu 24.04 ou plus récent, Debian 13, Linux Mint 22** : télécharge `emboite_<version>_amd64.deb`,
puis dans un terminal, dans le dossier du téléchargement :

```bash
sudo apt install ./emboite_*_amd64.deb
```

(Un double clic sur le fichier ouvre aussi la Logithèque, qui sait l'installer.)

**Fedora 44 ou plus récent, openSUSE Tumbleweed** : télécharge `emboite-<version>-1.x86_64.rpm`, puis :

```bash
sudo dnf install ./emboite-*.x86_64.rpm        # Fedora
sudo zypper install ./emboite-*.x86_64.rpm     # openSUSE
```

Emboîte apparaît dans le menu des applications (catégorie Éducation ou Développement). Le paquet
installe aussi le droit d'utiliser les ports USB des cartes : rien d'autre à faire, même pas de groupe
`dialout`. Si une carte était déjà branchée, débranche-la et rebranche-la.

Pour désinstaller : `sudo apt remove emboite` (ou `sudo dnf remove emboite`).

**Autres distributions (Arch, Manjaro...) ou processeur ARM (Raspberry Pi)** : installe depuis les
sources. Télécharge *Source code* (zip ou tar.gz), décompresse-le, puis dans ce dossier, dans un terminal :
`./Emboite_installer.sh` (ou `./Emboite_installer.sh --user` pour l'installer seulement pour
toi). Le script installe ce qui manque (apt, dnf, pacman ou brew), compile et installe Emboîte.
Pour le désinstaller : `./Emboite_installer.sh --uninstall` (ajoute `--user` si tu l'as installé avec
`--user`), même si tu as supprimé le dossier de compilation.
Le script a besoin de `make` (ou `ninja`), et des droits administrateur (root ou `sudo`) seulement pour
installer les paquets manquants ou pour installer hors de tes dossiers : sans eux, il s'arrête et
propose `--user`.
Dans ce cas, sur Linux, pour pouvoir envoyer les programmes sur la carte, tape une fois
`sudo usermod -aG dialout $USER` puis ferme ta session et rouvre-la.
Avec `--no-deps`, le script ne touche pas aux paquets du système (installe-les toi-même avant) ;
`--deps-only` les installe seulement, puis s'arrête. `./Emboite_installer.sh --help` liste toutes les options.

### Mises à jour

Au démarrage, Emboîte regarde en arrière-plan si une nouvelle version existe et la propose
(*Télécharger et installer*, *Nouveautés* ou *Plus tard* : rien n'est obligatoire). Après *Plus tard*, les
*Paramètres* (engrenage) montrent toujours la version trouvée, sans revérifier ; on peut aussi y vérifier,
ou désactiver cette recherche.

- Windows : *Télécharger et installer* lance l'installeur de la nouvelle version et ferme Emboîte ;
  si ton projet n'est pas enregistré, une question te propose d'abord de l'enregistrer, de l'ignorer ou
  d'annuler. Le bouton tourne pendant le téléchargement de l'installeur. Si le téléchargement échoue
  (proxy, antivirus, réseau filtré), ton navigateur télécharge l'installeur à la place : lance-le une fois
  téléchargé. Avant de le lancer, Emboîte vérifie que l'installeur téléchargé est bien celui publié
  (empreinte SHA-256 de la liste `SHA256SUMS.txt` de la version) ; sinon, il passe aussi par le navigateur.
  Seule une version plus récente est installée. Pour vérifier un fichier toi-même, lance
  `gh attestation verify <fichier> -R Zargith/Scratch2Arduino` : chaque fichier d'une version porte une
  preuve qu'il a été construit par la CI du projet (voir la
  [politique de signature](../code-signing-policy.md), en anglais). Si tu refuses la question d'administrateur de Windows, la
  mise à jour est simplement annulée. Si tu modifies ton projet pendant le téléchargement, Emboîte
  redemande avant de se fermer.
- macOS : *Télécharger* récupère le `.dmg` de ton Mac dans le navigateur ; ouvre-le et glisse
  Emboîte dans Applications comme la première fois.
- Linux : *Télécharger* ouvre la page de la version : télécharge le nouveau `.deb` ou `.rpm` et installe-le
  comme la première fois : il remplace l'ancienne version, tes projets et tes réglages sont gardés.
  Installé depuis les sources : les *Paramètres* donnent les commandes à lancer.

### Les outils des cartes

L'installeur Windows fournit les outils des Arduino Uno, Nano, Mega, Leonardo et Micro. Sur macOS et Linux, ils se
téléchargent au premier Vérifier, Téléverser ou Live (il faut Internet une fois). Les autres cartes sont des
**paquets facultatifs**, téléchargés seulement si tu les veux (il faut Internet cette fois-là, puis plus
jamais) :

| Paquet | Cartes | À télécharger | Sur le disque |
|---|---|---|---|
| Cartes Arduino megaAVR | Arduino Nano Every | environ 40 Mo | environ 290 Mo |
| Cartes Arduino Uno R4 | Arduino Uno R4 Minima, Uno R4 WiFi | environ 125 Mo | environ 730 Mo |
| Cartes Raspberry Pi Pico | Raspberry Pi Pico, Pico W | environ 450 Mo | environ 2,1 Go |
| Cartes ESP8266 | ESP8266 (NodeMCU) | environ 125 Mo | environ 480 Mo |
| Cartes ESP32 | ESP32 (DevKit) | environ 2 Go | environ 8 Go |

- Dans les **Paramètres** (roue crantée), *Cartes supplémentaires* les liste avec leur taille : **Installer**,
  **Mettre à jour** (une version plus récente pour Emboîte) ou **Supprimer** pour libérer la place
  (une question est posée avant).
- Dans la liste **Carte**, une carte dont le paquet manque est marquée "(à installer)". La choisir, ouvrir un
  projet fait pour elle, ou cliquer sur Vérifier, Téléverser ou Live propose de télécharger son paquet, avec
  sa taille. Tu peux répondre *Plus tard* : la carte reste choisie, et la **carte virtuelle** marche déjà avec
  elle.
- Pendant qu'un paquet s'installe, **Annuler l'installation** (dans *Cartes supplémentaires*, ou dans la question
  qui propose le paquet) l'arrête tout de suite. Une première installation est alors supprimée, pour qu'aucun outil
  à moitié installé ne reste ; annuler une mise à jour garde la version déjà installée.
- Pendant qu'un paquet s'installe, le nombre d'octets écrits sur le disque monte sous le bouton : un téléchargement
  lent n'est pas bloqué tant qu'il monte. Une installation qui n'écrit plus rien pendant dix minutes est arrêtée avec
  un message qui le dit (aucune limite de durée pour une installation qui avance).
- Fermer Emboîte pendant qu'il actualise la liste des cartes arrête tout de suite, et aucun paquet
  n'est alors installé (réessaie plus tard). Une fois l'installation d'un paquet commencée, la fermeture attend
  la fin de l'installation, pour que les outils de la carte ne restent jamais à moitié installés.

Emboîte garde sa propre copie de ces outils : il ne modifie pas un Arduino IDE installé sur le même
ordinateur.

### Tu utilisais Scratch2Arduino ?

Emboîte est le nouveau nom de Scratch2Arduino. L'installer remplace l'ancienne version (sur macOS avec le `.dmg`,
supprime toi-même l'ancienne application).

- Tes réglages, tes projets récents, tes blocs enregistrés et les cartes déjà téléchargées sont repris.
- Tes anciens projets (`.s2a`) et blocs exportés (`.s2ablocks`) s'ouvrent toujours. Quand tu enregistres un ancien
  projet, Emboîte te demande où créer un nouveau fichier `.emboite` ; l'ancien fichier n'est pas modifié.
- Tes projets restent dans le dossier `Documents/Scratch2Arduino` ; les nouveaux vont dans `Documents/Emboite`.
- Mode Live : la première fois, branche la carte en USB pour mettre à jour son petit programme. Son réseau
  Wi-Fi et son nom Bluetooth deviennent ensuite `Emboite-xxxx`. Il faut chercher de nouveau les cartes Bluetooth.

## 2. Brancher la carte

1. Branche la carte avec un câble USB **de données** (certains câbles ne servent qu'à recharger : si la
   carte n'apparaît jamais, essaie un autre câble).
2. Dans la barre du haut, choisis la **Carte** : Arduino Uno, Nano, Mega 2560, Leonardo, Micro, Nano Every,
   Uno R4 Minima ou WiFi, Raspberry Pi Pico ou Pico W, ESP32 DevKit ou ESP8266 NodeMCU (toutes sauf les cinq
   premières demandent d'abord leur paquet, voir [Les outils des cartes](#les-outils-des-cartes)). **Premier
   téléversement sur une Raspberry Pi Pico neuve** : débranche-la, garde son bouton **BOOTSEL** appuyé en la
   rebranchant, relâche-le (elle apparaît comme une clé USB), puis clique sur Téléverser ; ensuite, plus besoin
   du bouton. Sur une Pico, les broches s'appellent GP0 à GP28 (comme sur la carte) et la LED de la carte est
   la broche "LED".
3. Choisis le **Port** : la liste montre les cartes branchées. Si elle est vide, clique sur
   **Chercher les cartes branchées** (la flèche qui tourne, à côté). Quand une carte reconnue remplace
   celle que tu avais choisie, ou quand la carte choisie est débranchée, un message le dit. Si les cartes ne peuvent pas être cherchées (outils des cartes absents), rien ne s'affiche au démarrage : un clic sur la flèche qui tourne explique pourquoi, et le port choisi reste. Pendant le démarrage ou le fonctionnement du mode Live, les listes de carte et de port sont grisées. Pendant le mode Live, une vérification ou un téléversement, le port choisi ne change pas.

> Débranche toujours la carte avant de modifier les fils, et vérifie le montage avant de la rebrancher.

## 3. La fenêtre

- **Barre du haut**, de gauche à droite : le nom du projet ; *Nouveau*, *Ouvrir*, *Enregistrer*,
  *Projets récents* ; la carte et le port ; *Tutoriels et aide* ; *Moniteur série* ; *Wi-Fi* (seulement pour
  une ESP32 ou une ESP8266) et *Bluetooth* (ESP32, ou carte Arduino avec un module HC-05 / HC-06) ; *Schéma de câblage* ; **Live**, **Vérifier**,
  **Téléverser** ; les **Paramètres** (l'engrenage : langue, apparence claire ou sombre, recherche d'une nouvelle version, *Signaler un problème* qui ouvre une page GitHub déjà remplie avec ta version, ton système et ta carte). Sur un petit écran, Live, Vérifier et Téléverser ne montrent que
  leur icône. Passe la souris sur un bouton à icône pour lire son nom.
- **Palette** (à gauche) : les familles de blocs, avec une couleur chacune. Clique sur une famille pour
  voir ses blocs.
- **Zone de travail** (au centre) : là où tu assembles les blocs. La molette fait défiler ; les boutons
  **+**, **−** et **=** (en bas à droite) zooment ; la **poubelle** jette les blocs qu'on y dépose.
- **Panneaux** (à droite, quand ils sont ouverts) : les valeurs en direct du mode Live, le moniteur série.
- **Message d'état** (en bas) : ce qui se passe ("Vérification du programme...") et les problèmes à
  corriger. Chaque message commence par son état en mots et une icône : "Problème", "C'est fait" ou "Info". Il reste à l'écart des panneaux et du tutoriel, et sa croix le ferme.

![La fenêtre d'Emboîte avec l'exemple Clignotant : la barre du haut, la palette des familles de blocs à gauche et le programme dans la zone de travail](../images/fr/editor-blink.png)

Les **Paramètres** (l'engrenage) :

![La fenêtre Paramètres : langue, apparence (comme l'ordinateur, clair ou sombre), mises à jour et cartes supplémentaires](../images/fr/settings.png)

La même fenêtre en apparence **sombre**, ici en mode Live sur la carte virtuelle :

![Emboîte en apparence sombre : l'exemple Bouton et LED en mode Live, avec la carte virtuelle en bas de la fenêtre](../images/fr/dark-live-virtual-board.png)

## 4. Construire un programme avec des blocs

- **Ajouter un bloc** : fais-le glisser depuis la palette vers la zone de travail.
- **Accrocher** : approche un bloc sous un autre, ou dans la "bouche" d'un bloc comme
  *répéter indéfiniment* : il s'emboîte quand une ombre grise apparaît.
- **Remplir une case** : clique dans une case blanche pour taper un nombre ou un texte ; glisse un bloc
  arrondi (une valeur) ou hexagonal (une condition, vrai ou faux) dans l'emplacement qui a sa forme.
- **Choisir dans un menu** : clique sur la petite flèche (un numéro de broche, *HAUT* / *BAS*, une
  couleur, une note...).
- **Déplacer** : glisser un bloc emporte aussi tous les blocs accrochés en dessous.
- **Supprimer** : glisse le bloc vers la palette ou la poubelle, ou sélectionne-le et appuie sur
  *Suppr*.
- **Clic droit sur un bloc** : dupliquer, ajouter un commentaire, supprimer, *Enregistrer dans Mes blocs*.
- **Annuler / rétablir** : Ctrl+Z / Ctrl+Y (voir les [raccourcis](#14-raccourcis-clavier)).

Un programme commence **toujours** par le bloc **quand le programme démarre** (famille *Événements*).
Les blocs qui ne sont accrochés à aucun bloc de départ sont **grisés** : ils ne sont pas envoyés à la
carte, comme des brouillons. Tu peux en laisser traîner pendant que tu cherches.

Pendant que tu construis, l'éditeur ne t'interrompt jamais : les erreurs ne sont cherchées que quand tu
cliques sur **Vérifier**, **Téléverser** ou **Live**.

## 5. Les familles de blocs

| Famille | À quoi elle sert | Exemples de blocs |
|---|---|---|
| Événements | Le départ du programme | quand le programme démarre |
| Contrôle | Attendre, répéter, choisir | attendre 1 secondes, répéter 10 fois, répéter indéfiniment, si ... alors ... sinon, attendre jusqu'à ce que |
| Broches | Les broches de la carte | allumer la LED intégrée, mettre la broche 13 à l'état HAUT, la broche 2 est à l'état HAUT, valeur analogique de la broche A0, mettre la sortie PWM de la broche 9 à 128 |
| Capteurs | Lire le monde | le bouton de la broche 2 est appuyé, position du potentiomètre (0 à 100), lumière mesurée, distance en cm (HC-SR04), température et humidité (DHT11, DHT22), joystick (position, direction, enfoncé), mouvement vu par un capteur PIR, obstacle devant un capteur infrarouge |
| Lumières | LED de couleur | LED RGB, ruban NeoPixel, matrice de LED 8x8 (MAX7219) |
| Son | Le buzzer | jouer 440 Hz pendant 1 secondes, faire sonner / arrêter le buzzer, note do 4 |
| Moteurs | Faire bouger | servomoteur (0 à 180°), moteur à courant continu par un pont en H (L298N, L293D), moteur pas à pas 28BYJ-48 (carte ULN2003) tourné d'un angle |
| Écrans | Afficher du texte | écran LCD 16x2 (module I2C ou 16 broches), écran OLED SSD1306, afficheur 4 chiffres TM1637 |
| Opérateurs | Calculer, comparer | + − x /, nombre aléatoire, convertir, <, >, =, et, ou, non |
| Variables | Retenir des valeurs | *Créer une variable*, mettre ... à ..., ajouter ... à ... |
| Fonctions | Réutiliser un groupe de blocs | *Créer une fonction*, définir ..., appeler ... |
| Moniteur série | Écrire à l'ordinateur | écrire ... sur le moniteur série |
| Téléphone (ESP32, ou Arduino avec un module HC-05 / HC-06) | Parler à un téléphone par Bluetooth | module Bluetooth HC-05 / HC-06, le téléphone a envoyé ..., nombre reçu du téléphone, envoyer ... au téléphone |
| Mon code | Les fonctions et les variables de ton code | un bloc par fonction ou variable de l'onglet **Mon code**, voir [Écrire du code : "Mon code"](#11-écrire-du-code--mon-code) |
| Mes blocs | Tes groupes de blocs enregistrés | voir [Mes blocs](#mes-blocs) |

Passe la souris sur un bloc de la palette : une bulle explique ce qu'il fait et **comment brancher le
composant**. La liste complète est dans le [catalogue des blocs](../block-catalog.md) (en anglais).

## 6. Vérifier et téléverser

- **Vérifier** cherche les problèmes du programme puis le traduit en code Arduino (C++) et le compile,
  sans rien envoyer. C'est utile même sans carte branchée.
- **Téléverser** fait la même chose puis envoie le programme dans la carte. Il y reste, même débranchée :
  il redémarre chaque fois que la carte est alimentée (par USB, une pile ou un chargeur).
- La vue **Code** (en haut, à côté de *Blocs*) montre le code Arduino fabriqué à partir de tes blocs :
  une bonne façon de découvrir le "vrai" langage de l'Arduino.

![La vue Code : le code Arduino (C++) fabriqué à partir des blocs de l'exemple Clignotant, avec setup() et loop()](../images/fr/code-view.png)

Quand il y a un problème, le message d'état explique **ce qui ne va pas** et **comment le corriger**, et
le bloc concerné est mis en évidence dans la zone de travail. Le bouton **Montrer le bloc** du message
sélectionne ce bloc, aussi au clavier (Tab jusqu'au bouton, puis Entrée). Exemples :

- "Ton programme ne commence nulle part." -> ajoute *quand le programme démarre* et accroche tes blocs
  dessous ;
- "Il manque une condition dans le bloc "si ... alors"." -> glisse un bloc hexagonal dans la case vide ;
- "La broche 7 de la carte Arduino Uno ne sait pas faire "sortie PWM" (bloc "...")." -> choisis une des broches
  proposées (celles marquées d'un `~` sur la carte).

Son titre donne l'état en mots, **Problème**, **C'est fait** ou **Info**, avec une icône ; un lecteur d'écran annonce tout de suite un problème.

![Une erreur après Vérifier : la condition a été retirée du bloc "si ... alors ... sinon", qui est encadré en rouge, et le message d'état explique qu'il manque une condition et comment la remettre](../images/fr/check-error.png)

## 7. Le mode Live

Clique sur **Live** : les blocs s'exécutent **sur l'ordinateur**, qui commande la carte en direct par le
câble. Tu vois tout de suite l'effet d'un changement, sans téléverser :

- les scripts qui tournent sont **éclairés** ;
- le panneau de droite montre les **variables** et les **capteurs** lus par les blocs, avec un graphique
  des 30 dernières secondes ;
- modifie un bloc (un nombre, une broche, un bloc ajouté...) : la carte suit immédiatement. Tant qu'un
  bloc est incomplet (une case vide, une broche qui n'existe pas), la carte garde les blocs d'avant et un
  message explique pourquoi ; dès que les blocs sont complets, ils sont envoyés.

**Sorties du programme** : ce que ton programme écrit (bloc *écrire ... sur le moniteur série*, `print()`
en Python ou JavaScript) s'affiche dans le panneau du moniteur série, qui s'ouvre tout seul à la première
ligne. Pour déboguer, `printError()` (et `console.error()` en JavaScript) écrit en rouge, sur la sortie
d'erreur ; l'erreur qui arrête un programme y reste aussi, avec sa ligne, après l'arrêt.

**Vérification du câblage** : au démarrage du mode Live, avant tes blocs, Emboîte lit une seconde
les boutons et capteurs qu'ils utilisent. Si une valeur semble fausse, une carte *Vérifie le câblage*
dit quoi regarder : un bouton toujours appuyé, une broche qui "flotte" (valeurs qui changent toutes
seules : fil débranché ou résistance manquante), un capteur de distance sans écho, un capteur DHT qui ne
répond pas. *Voir les blocs* montre les blocs concernés. Ce sont des conseils : le programme tourne quand
même. Après avoir corrigé, relance Live pour vérifier encore.
Les mêmes conseils apparaissent pendant que tes blocs tournent : un capteur DHT qui ne répond plus (3 lectures
ratées de suite) ou un capteur de distance sans écho pendant une longue série de lectures est signalé une fois.

**Pas à pas** : pour comprendre ce que fait ton programme, clique sur **Pause** (à côté d'*Arrêter*,
touche F9). Les blocs s'arrêtent et le bloc qui va s'exécuter est éclairé. Chaque clic sur **Bloc
suivant** (F10) exécute ce bloc seulement : regarde la carte et les variables changer, un bloc à la fois.
Les blocs *attendre* ne font plus attendre en pas à pas. Avec plusieurs scripts, ils avancent chacun leur
tour. **Reprendre** (F9) relance le programme à vitesse normale. Le pas à pas marche pour les blocs (même
avec "Mon code"), pas pour un programme entier écrit en Python ou en JavaScript.

Pendant que Live tourne, un changement dans "Mon code" (Python ou JavaScript) est aussi pris en compte : le
code est rechargé et les blocs repartent avec lui (les variables reviennent à leur valeur de départ ; la carte garde ses broches telles quelles jusqu'à ce que les blocs les changent). Un programme entier tapé en Python ou en JavaScript
s'exécute une fois depuis son début : un changement demande d'arrêter Live et de le relancer.

La première fois, Emboîte propose d'installer sur la carte un petit programme, *Emboîte live*, qui
écoute les ordres de l'ordinateur (quelques secondes) : il demande d'abord ton accord, car le programme
déjà téléversé sur la carte est remplacé (tu pourras le renvoyer avec **Téléverser**). **Arrêter** pendant cette
installation l'interrompt : la carte garde son programme si l'envoi n'avait pas encore commencé. Clique sur **Arrêter** pour quitter le mode Live : les
sorties de la carte sont éteintes. Ouvrir un autre projet (Nouveau, Ouvrir, un exemple, Projets récents, ou la récupération d'une copie de sauvegarde) quitte aussi le mode Live de la même façon. Pour que la carte fonctionne seule, sans ordinateur, utilise
**Téléverser**.

**Sans carte : la carte virtuelle**. Pas de carte sous la main ? Choisis le port **Carte virtuelle
(sans matériel)**, puis clique sur **Live** (c'est le port choisi tout seul quand aucune carte n'est
branchée). Le panneau *Carte virtuelle* s'ouvre en bas de l'écran : à droite, **le schéma de câblage de
ton projet prend vie** ; à gauche, les réglages. Le bouton en haut à droite du schéma l'agrandit.

- Sur le schéma, les **sorties** suivent les blocs : les LED s'allument (plus ou moins fort en PWM), la LED
  RGB prend sa couleur, la LED "L" de la carte suit la broche 13, le bras du servomoteur et l'axe du moteur
  pas à pas tournent, les écrans LCD, OLED et l'afficheur 4 chiffres montrent leur texte, le ruban
  NeoPixel et la matrice de LED leurs couleurs, et le buzzer vibre (avec le son, que le bouton haut-parleur
  coupe).
- Sur le schéma aussi, **clique et garde appuyé** sur un bouton poussoir, sur le joystick (pour
  l'enfoncer), sur le capteur de mouvement PIR ou sur le capteur d'obstacle : la carte le voit tant que tu
  restes appuyé.
- À gauche, les **réglages** de ce qui ne se manipule pas sur un dessin : curseurs d'un potentiomètre, d'un
  capteur de lumière, des axes du joystick, d'un capteur de distance ou d'un capteur DHT (température et
  humidité) ; avec les blocs *Téléphone*, écris le message du téléphone en bas des réglages.

Les composants affichés sont ceux du schéma de câblage, calculés à partir de tes blocs. Tout le reste du
mode Live marche aussi : pas à pas, variables, moniteur série, Python et JavaScript. La carte virtuelle ne
reçoit pas de programme : pour **Téléverser**, branche une vraie carte et choisis son port.

![L'exemple Bouton et LED en mode Live sur la carte virtuelle : le bouton poussoir du schéma est maintenu appuyé, la LED rouge est allumée, les blocs qui tournent sont éclairés et le panneau Valeurs en direct trace la broche 2](../images/fr/live-virtual-board.png)

## 8. Le moniteur série

Le bouton **Moniteur série** ouvre un panneau qui affiche ce que la carte écrit avec le bloc
*écrire ... sur le moniteur série*. Téléverse ton programme, puis clique sur **Connecter** (vitesse 9600 ; pour un programme écrit en C++, choisis la vitesse de son
`Serial.begin` : 9600, 19200, 57600 ou 115200).
Une ligne tapée en bas est envoyée à la carte. Pendant un téléversement le moniteur se met en pause puis
se reconnecte. En mode Live, le panneau montre ce que les blocs écrivent. Tant qu'Emboîte utilise le
port de la carte, les autres programmes qui essaient de l'ouvrir ensuite (Arduino IDE, autre moniteur série,
deuxième fenêtre d'Emboîte) sont refusés. Sous Linux et macOS, un programme qui a ouvert le port avant
Emboîte peut ne pas être refusé : ferme-le avant de te connecter.

## 9. Le schéma de câblage

Le bouton **Schéma de câblage** (dans la vue Blocs comme dans la vue Code) montre comment brancher les
composants **utilisés par tes blocs** :

- **Schéma de câblage** : la carte, une platine d'essai et les composants, avec un fil de couleur par
  branchement (molette ou double-clic pour zoomer, glisser pour se déplacer ; au clavier + et - zooment, les
  flèches déplacent ; *Enregistrer l'image* pour l'imprimer) ;
- **Composants à brancher** : le même câblage en tableau - chaque patte de chaque composant, la broche
  de la carte où elle va et ce qu'il faut mettre entre les deux (par exemple la résistance de 220 Ω d'une
  LED) ; *Voir les blocs* montre les blocs concernés ;
- **Montage de l'exemple** (pour un exemple) : le montage dessiné à la main.

![L'onglet Schéma de câblage de l'exemple Bouton et LED : la carte Arduino Uno, une platine d'essai avec le bouton poussoir, la résistance et la LED, et un fil de couleur par branchement](../images/fr/wiring-diagram.png)

**Programme écrit en code** : en mode expert (programme entier en C++, Python ou JavaScript) et pour
"Mon code", le schéma est calculé à partir de ton code. Emboîte y cherche les composants :
`monServo.attach(9)` est un servomoteur sur la broche 9, `DHT capteur(4, DHT22)` un DHT22 sur la broche 4,
`pinMode(2, INPUT_PULLUP)` avec `digitalRead(2)` un bouton, `analogRead(A0)` un capteur analogique,
`tone(8, ...)` un buzzer, `pulseIn()` un capteur de distance, `digitalWrite` une LED (ou autre sortie)...
Les broches écrites en nombres ou en constantes (`const int led = 13;`, `#define BOUTON 2`) sont
comprises ; une broche rangée dans une variable qui change ne l'est pas. Le tableau dit à quelle ligne du
code chaque composant a été trouvé.

Le schéma prévient aussi quand une broche sert à deux composants, quand un écran I2C n'a plus ses broches
SDA/SCL, ou quand les composants demandent plus de courant qu'un port USB n'en donne.

Rappels pour la platine d'essai : les 5 trous d'une même colonne (a à e, ou f à j) sont reliés ; les
rangées **+** (rouge) et **−** (bleu) des bords sont reliées sur toute leur longueur. Fil rouge = 5V,
fil noir = GND.

## 10. Variables, fonctions et "Mes blocs"

### Variables

Une variable est une boîte qui retient une valeur (un score, une distance...). Dans la famille
*Variables*, clique sur **Créer une variable** et donne-lui un nom. Utilise ensuite *mettre ... à ...*,
*ajouter ... à ...* et le bloc arrondi qui porte son nom. En mode Live, sa valeur s'affiche à droite.

### Fonctions

Une fonction donne un nom à un groupe de blocs pour le réutiliser (comme "Mes blocs" de Scratch).
Dans la famille *Fonctions*, clique sur **Créer une fonction**, accroche des blocs sous **définir ...**,
puis utilise **appeler ...** autant de fois que tu veux. Une fonction ne s'exécute pas toute seule au
démarrage, et elle ne peut pas s'appeler elle-même. Clic droit sur *définir* pour la renommer ou la
supprimer. Exemple : le [Feu tricolore](tutorials/02-traffic-light.md).
Quand plusieurs scripts tournent en même temps, chaque *appeler* recopie les blocs de la fonction : des
fonctions qui en appellent d'autres de nombreuses fois peuvent devenir trop grosses, et *Vérifier* dit
alors quel appel changer.

Une fonction peut aussi avoir des **entrées** (jusqu'à 4) : des nombres que chaque *appeler* lui donne.
Par exemple une fonction *biper* avec les entrées *fois* et *durée* peut biper 3 fois vite ou une seule
fois longtemps. Dans la fenêtre de **Créer une fonction** (ou clic droit sur *définir* -> **Modifier la
fonction**), clique sur **Ajouter une entrée** et donne-lui un nom. Le bloc *appeler* a alors une case
pour chaque entrée, et la famille *Fonctions* a un bloc au nom de chaque entrée : mets-le dans la
fonction (par exemple dans "répéter ... fois") pour utiliser le nombre de l'appel. En dehors de sa
fonction, ce bloc n'a pas de nombre : *Vérifier* te le dit.

### Mes blocs

Pour garder un groupe de blocs **pour tous tes projets** : clic droit sur le premier bloc ->
**Enregistrer dans Mes blocs** (les blocs accrochés dessous sont gardés aussi). Le groupe apparaît dans
la famille *Mes blocs* : clique dessus pour l'ajouter à ton projet. **Gérer mes blocs** permet de les
renommer, de les supprimer, de les **exporter** (fichier `.emblocs`) et de les **importer** sur un autre
ordinateur.

Si tes groupes enregistrés ne peuvent pas être lus (un fichier abîmé, ou des groupes enregistrés par une
version plus récente d'Emboîte), un message le dit au démarrage de l'éditeur. Rien n'est perdu :
les groupes d'une version plus récente sont laissés tels quels (mets à jour Emboîte pour les voir),
et avant de remplacer un fichier abîmé, une copie nommée `library.damaged-....json` est gardée dans ton
dossier de données (le message dit où). Si le fichier est seulement occupé (un autre programme l'utilise),
rien n'est modifié : relance Emboîte un peu plus tard.

![La famille Mes blocs : le bouton Gérer mes blocs et le groupe "Bouton qui allume une LED" qui vient d'être enregistré](../images/fr/my-blocks.png)

## 11. Écrire du code : "Mon code"

Quand les blocs ne suffisent plus, écris tes propres fonctions en **C++**, **Python** ou **JavaScript** à
côté des blocs : elles deviennent de nouveaux blocs.

![La vue Code en apparence sombre : les onglets Code des blocs et Mon code, et le code Arduino (C++) de l'exemple Bouton et LED](../images/fr/dark-code-view.png)

1. En haut, passe la **Vue** de *Blocs* à **Code**. L'onglet **Code des blocs** montre le code Arduino
   fabriqué à partir de tes blocs (en lecture seule).
2. Onglet **Mon code** : choisis un langage. Un exemple s'affiche (une variable `vitesse`, des fonctions
   `clignoter` et `moyenne`) : modifie-le ou remplace-le. L'éditeur colore le code et propose des
   complétions (mots du langage, fonctions Arduino, noms déjà écrits).
3. Reviens à la vue **Blocs** : la famille **Mon code** contient un bloc par fonction (avec des cases pour
   ses nombres), un bloc pour le résultat d'une fonction, et des blocs pour lire ou changer chaque variable
   (nombres, et textes `String` en C++). Une constante, ou une variable que ton code change lui-même dans
   une de ses fonctions (son état, comme `lampe` d'un interrupteur), a seulement un bloc pour la lire : un
   bloc qui la changerait dérangerait ton code.

- En **C++**, ton code est compilé avec les blocs : *Vérifier* et *Téléverser* marchent comme d'habitude.
- En **Python** ou **JavaScript**, ton code tourne sur l'ordinateur, avec le bouton **Live** (avec les
  fonctions `digitalWrite`, `analogRead`, `delay`... de l'Arduino). *Téléverser* marche aussi : ton code
  est alors traduit en C++ et compilé avec les blocs. Si une ligne ne peut pas être traduite, le message
  donne son numéro. Les nombres donnent les mêmes résultats qu'en Live : `x * 100` ne déborde pas et
  `7 / 2` vaut 3,5.
- Les erreurs de ton code s'affichent sur leur ligne, seulement quand tu cliques sur *Vérifier*,
  *Téléverser* ou *Live*. *Supprimer mon code* (dans l'onglet) l'enlève du projet.
- **Changer de langage** : choisis un autre langage pour "Mon code" (ou pour le programme en mode
  expert) et ton code est **converti** : C++, Python et JavaScript dans tous les sens, même le C++ fait à
  partir des blocs que tu n'as pas modifié (seul un exemple vide est remplacé par celui du nouveau langage). Les variables, les
  fonctions, les si / sinon, les boucles et les fonctions Arduino sont traduits ; ce que la conversion ne
  sait pas traduire reste en commentaires, et le message dit quelles lignes reprendre à la main (une ligne
  avec énormément de parenthèses ou d'opérations à la suite aussi).
- **Mode expert** : tout le programme peut aussi être écrit en texte (*Programme entier en C++, Python
  ou JavaScript*) ; *Aide du langage* rappelle les fonctions disponibles. En C++, le programme commence
  avec "Mon code", puis le code de tes blocs ; en Python ou en JavaScript, ce même code est traduit
  directement dans le langage choisi. Tes blocs et "Mon code" restent gardés : en revenant aux
  blocs, tu les retrouves, et en repassant en mode expert, Emboîte propose de reprendre le code
  que tu avais écrit.

### Bibliothèques Arduino

Une **bibliothèque** ajoute des fonctions toutes prêtes à ton code C++ (lire un capteur rare, décoder
du JSON...). Les blocs installent les leurs tout seuls ; pour ton propre code, utilise le bouton
**Bibliothèques Arduino** (icône de livres, en haut à droite) :

1. Onglet **Chercher** : tape un nom ou un mot-clé (par exemple `json`), puis *Chercher*. La première
   fois, la liste des bibliothèques est téléchargée (il faut Internet). C'est la liste officielle d'Arduino
   (Library Manager), la même que sur [docs.arduino.cc/libraries](https://docs.arduino.cc/libraries/) : le
   lien est rappelé sous la recherche. Les descriptions sont en anglais.
2. *Ajouter au projet* installe la bibliothèque (sa dernière version, ou celle choisie dans la liste) et
   l'ajoute au projet.
3. Onglet **Ce projet** : la ligne `#include <...>` à écrire en haut de "Mon code" est indiquée.
   *Retirer du projet* l'enlève de la liste.
4. Onglet **Installées** : tout ce qui est installé sur l'ordinateur, avec *Mettre à jour* et
   *Désinstaller*.

Les bibliothèques du projet sont enregistrées dans le fichier `.emboite` : sur un autre ordinateur, *Vérifier*
les installe toutes seules. Si ton code utilise une bibliothèque absente, le message de *Vérifier* donne
son nom et propose des bibliothèques qui pourraient la contenir.

## 12. Projets : enregistrer, ouvrir, partager

![La galerie Nouveau projet : le projet vide et les exemples (Clignotant, Feu tricolore, Bouton et LED...) avec leur montage, leur niveau Novice ou Avancé, leur matériel et un lien vers leur tutoriel](../images/fr/gallery.png)

- **Nouveau** ouvre la galerie : un **projet vide** ou un **exemple** (avec son matériel et son schéma).
  Certains exemples existent en plusieurs versions, au choix sur la carte : un autre montage (écran I2C
  ou 16 broches), ou un autre niveau - **Novice** (blocs seuls) ou **Avancé** (avec "Mon code"). Un
  exemple ouvert est une copie : enregistre-le pour garder tes changements.
- **Enregistrer** (Ctrl+S) écrit un fichier **`.emboite`**, rangé par défaut dans
  `Documents/Emboite`. Ce fichier contient tout le projet : c'est lui qu'on envoie à quelqu'un,
  qu'on met sur une clé USB ou qu'on rend à son professeur. Si tu tapes un nom sans `.emboite` et qu'un projet
  porte déjà ce nom, Emboîte te demande avant de le remplacer.
  Le nouveau fichier est écrit à côté de l'ancien et ne le remplace qu'une fois complet : si l'ordinateur
  s'arrête pendant l'enregistrement, la version précédente reste.
  C'est une archive zip : renommé en `.zip`, il montre `project.json` (les blocs) et le code tapé
  ("Mon code" dans `my_code.cpp`, `.py` ou `.js` ; un programme écrit en texte dans `program.cpp`,
  `.py` ou `.js`).
- **Ouvrir** relit un `.emboite`. Sous Windows, un double-clic sur un `.emboite` l'ouvre aussi, et on peut
  déposer un projet sur l'icône d'Emboîte. Si ton projet a des modifications non enregistrées,
  Emboîte te demande d'abord si tu veux vraiment le remplacer (comme pour **Nouveau** et **Projets récents**).
  Un projet fait avec une version plus récente d'Emboîte peut contenir des blocs ou des réglages
  que ta version ne connaît pas : elle te prévient qu'une partie du projet, ou tout, peut être perdue, et
  ne l'ouvre que si tu acceptes. Pour ne rien perdre, mets plutôt Emboîte à jour.
- **Projets récents** (l'horloge) rouvre les derniers projets, chacun avec une image de ses blocs ou de son code.
- **Sauvegarde automatique** : toutes les 15 secondes, une copie de secours est gardée. Si le logiciel
  ou l'ordinateur s'arrête, Emboîte propose au démarrage suivant de **récupérer** le projet.
  Chaque fenêtre garde sa propre copie : au démarrage, une copie n'est proposée que si la fenêtre qui l'a
  faite n'est plus ouverte, si bien qu'une autre fenêtre encore ouverte ne voit pas ton travail.
  Si la copie ne peut pas être écrite (disque plein par exemple), elle est retentée, et un message
  te demande d'enregistrer ton projet après plusieurs échecs. Un projet ouvert en double-cliquant
  sur son fichier remplace la copie de secours : elle n'est alors plus proposée.

## 13. Sans fil : Wi-Fi et Bluetooth (ESP32, ESP8266)

Une carte ESP32 ou ESP8266 peut être commandée en mode Live **sans câble** :

- **Wi-Fi** (ESP32, ESP8266) : lance une fois le mode Live par le câble USB. La carte crée ensuite son
  propre réseau **Emboite-xxxx** (mot de passe `emboite-live`) : connecte l'ordinateur à ce réseau et
  choisis le port **Wi-Fi - réseau de la carte**. Pour choisir un autre mot de passe (pour que personne
  autour ne puisse commander ton robot), mets le bloc **mot de passe du Wi-Fi de la carte** (famille
  Téléphone) sous "quand le programme démarre", avec 8 à 63 lettres, chiffres ou signes (sans accents),
  et lance une fois le mode Live par le câble USB : Emboîte demande d'abord de confirmer, puis la
  carte le prend (un projet sans ce bloc ne change jamais le mot de passe de la carte). Connecte ensuite l'ordinateur à
  "Emboite-..." avec ce mot de passe. En Python ou en JavaScript, écris `boardWifiPassword("...")`. Le mode
  Live par le Bluetooth l'utilise aussi. Le mot de passe est enregistré dans le projet : quelqu'un à qui
  tu donnes le projet peut le lire. Le bouton **Wi-Fi** permet aussi de lui faire rejoindre
  le réseau de la maison ou de l'école (l'ordinateur garde alors Internet). Si la carte n'a pas
  encore le programme Live, Emboîte demande d'abord s'il peut l'envoyer (le programme déjà sur la carte est
  remplacé) ; **Annuler** n'envoie rien.
- **Bluetooth** (ESP32) : lance une fois le mode Live par le câble USB, puis bouton **Bluetooth** ->
  **Chercher les cartes** -> choisis ta carte "Emboite-...". Sur Mac, connecte d'abord "Emboite-..." dans
  *Réglages Système > Bluetooth*.
- **Module Bluetooth HC-05 / HC-06** (Uno, Nano, Mega) : une carte Arduino n'a pas de Bluetooth, mais
  un module HC-05 ou HC-06 lui en donne un pour le mode Live. Bouton **Bluetooth** :
  1. Branche le module : VCC sur 5V, GND sur GND, **TXD** du module sur la broche qui reçoit (10 par
     défaut), **RXD** du module sur la broche qui envoie (11 par défaut) à travers un pont diviseur
     (1 kΩ entre la broche et RXD, 2 kΩ entre RXD et GND), car RXD n'accepte que 3,3 V.
  2. Carte branchée en USB, choisis les broches et clique sur **Enregistrer sur la carte** : la
     carte retient les broches. Si elle n'a pas encore le programme Live, Emboîte demande
     d'abord s'il peut l'envoyer (le programme déjà sur la carte est remplacé) ; **Annuler** laisse la
     carte comme elle est.
  3. Dans les réglages Bluetooth de l'ordinateur, appaire "HC-05" (ou "HC-06") avec le code **1234**
     (ou 0000), puis **Chercher les cartes** -> choisis ton module. Sur Mac, choisis ensuite le port
     "Bluetooth - HC-05" dans la liste des ports.

  Les blocs ne peuvent pas utiliser les deux broches du module : le mode Live le signale et montre les
  blocs à changer. Les broches 0 et 1 restent pour le câble USB. Sur une Mega, la broche qui reçoit doit
  être 10 à 13, 50 à 53 ou A8 à A15, ou alors utilise un de ses ports série (19 et 18, 17 et 16, 15 et 14).
  Le module est une simple liaison série : si l'ordinateur s'éloigne, la carte ne le sait pas et garde
  ses sorties ; le bouton **Arrêter** les éteint.
- **Téléphone avec un module** (Uno, Nano, Mega) : ajoute le bloc **module Bluetooth HC-05 / HC-06**
  sous "quand le programme démarre", avec les broches où le module est branché (même câblage que
  ci-dessus). Les blocs *Téléphone* passent alors par le module, en téléversement comme en mode Live
  par le câble USB. Sur le téléphone, l'appli se connecte à "HC-05" (code 1234 ou 0000). Sans ce bloc,
  la vérification le signale.
- **Téléphone** (ESP32) : les blocs *Téléphone* échangent des messages avec une appli de terminal
  Bluetooth sur le téléphone (par exemple "Serial Bluetooth Terminal" sur Android). Voir le
  [Robot télécommandé](tutorials/08-remote-robot.md).

Les programmes s'envoient toujours avec le câble USB.

## 14. Raccourcis clavier

| Raccourci (⌘ au lieu de Ctrl sur Mac) | Action |
|---|---|
| Ctrl+S | Enregistrer le projet |
| Ctrl+C / Ctrl+X | Copier / couper le bloc sélectionné, avec les blocs en dessous |
| Ctrl+V | Coller |
| Ctrl+Z | Annuler |
| Ctrl+Y ou Ctrl+Maj+Z | Rétablir |
| Suppr ou Retour arrière | Supprimer le bloc sélectionné |
| F9 / F10 | Mode Live : pause ou reprendre / exécuter le bloc suivant |

Quand tu tapes dans une case (un nombre, un texte, le nom du projet), ces touches agissent sur le texte.

### Construire un programme sans souris

Les blocs se lisent, se posent et se modifient aussi au clavier. Appuie sur Tab jusqu'à la zone des
blocs (ou clique dedans), puis :

| Touche | Action |
|---|---|
| Flèches | Passer d'un bloc ou d'une case à l'autre |
| N / B | Aller au groupe de blocs suivant ou précédent |
| Entrée | Modifier la case choisie, ou poser le bloc choisi dans la palette |
| T | Ouvrir la palette pour choisir un bloc |
| M | Déplacer le bloc avec les flèches, Entrée pour le poser |
| X | Détacher le bloc de ceux du dessus |
| Échap | Sortir de la palette ou d'un déplacement |
| / | Montrer ces touches dans l'application |


## 15. En cas de problème

| Ce qui se passe | Que faire |
|---|---|
| La liste des ports est vide | Clique sur *Chercher les cartes branchées* : si les cartes ne peuvent pas être cherchées, un message explique pourquoi (rien ne s'affiche au démarrage). Essaie un autre câble (certains ne transportent pas de données) ou un autre port USB. Sur Linux, vérifie le groupe `dialout` ([installation](#1-installer-emboîte)). Les cartes "compatibles" à puce CH340 demandent parfois un pilote sous Windows et macOS. |
| "Les outils de cette carte ont besoin de Rosetta" (Mac à puce Apple) | Clique sur *Installer Rosetta* dans le message (ou tape `softwareupdate --install-rosetta --agree-to-license` dans le Terminal), puis réessaie. |
| macOS : la liste des ports montre `/dev/cu.debug-console` ou `Bluetooth-Incoming-Port` | Ces ports appartiennent à macOS, pas à une carte : passe à la version 1.3.2 ou plus récente, qui les cache. Sans carte branchée, choisis *Carte virtuelle*. |
| "Impossible d'utiliser le port de la carte" | Un autre programme utilise la carte : ferme l'Arduino IDE ou un autre moniteur série, puis réessaie. |
| "Le port de la carte est déjà utilisé par un autre programme ou une autre fenêtre d'Emboîte" | Ferme l'Arduino IDE, l'autre moniteur série ou l'autre fenêtre d'Emboîte (ou arrête son mode Live et son moniteur série), puis réessaie. S'il apparaît à l'ouverture du moniteur série, arrête d'abord le mode Live de cette fenêtre. |
| "Un programme Python tourne déjà en mode Live" (Vérifier) | Arrête le mode Live (bouton Stop), puis vérifie de nouveau. |
| "Ce programme utilise trop de mémoire" (Python) | Une liste ou un texte grandit sans fin dans une boucle : vide-le, ou ne garde que ses dernières valeurs. |
| "Cette ligne est trop imbriquée" (Python) | Découpe la ligne en plusieurs lignes, avec des variables pour les parties intérieures. |
| "Ce module n'est pas disponible dans Emboîte" (Python) | `json` et `pickle` ne peuvent pas être utilisés : garde tes valeurs dans des listes et des variables. |
| "Emboîte ne peut pas ouvrir sa fenêtre" au démarrage | Sous Windows, installe Microsoft Edge WebView2 (le lien est dans le message), puis relance. Sous Linux, installe le paquet WebKitGTK (`libwebkit2gtk-4.1`). |
| "La carte ne répond pas" | Débranche la carte, rebranche-la, choisis de nouveau son port, puis réessaie. Vérifie que la bonne carte est choisie (Uno, Nano...). |
| "Le Bluetooth de l'ordinateur est éteint ou absent" | Allume le Bluetooth dans les réglages de l'ordinateur (ou branche un adaptateur Bluetooth), puis clique de nouveau sur *Chercher les cartes*. |
| "Le Bluetooth a besoin du paquet bluez" (Linux) | Installe-le (`sudo apt install bluez`), puis réessaie. |
| "Impossible de joindre la carte par le Bluetooth" | La carte doit être allumée, près de l'ordinateur et avoir le programme Live (nom Emboite-...) ; un module HC-05 / HC-06 doit d'abord être appairé avec l'ordinateur. |
| "L'adresse de la carte est introuvable sur le réseau" (Wi-Fi) | Le message arrive au bout de 5 secondes au plus. Vérifie l'adresse, et que l'ordinateur est sur le même réseau Wi-Fi que la carte (ou sur son propre réseau "Emboite-..."). |
| "La connexion avec la carte a été coupée" (Wi-Fi, Bluetooth) | La carte s'est éteinte ou est trop loin : vérifie-la, puis relance le mode Live. |
| "La carte a refusé une commande (D 13)..." (Live) | Les blocs continuent de tourner, mais la carte ne fait pas ce que le bloc demande : la broche de ce bloc n'existe pas sur cette carte, ou elle est réservée. Change la broche du bloc. |
| "Tes changements ne sont pas encore envoyés à la carte : ..." (Live) | Les blocs que tu viens de changer ne peuvent pas encore tourner (par exemple une case vide ou une broche que la carte n'a pas). Ils sont mis en évidence dans l'éditeur, et la carte continue avec les blocs précédents jusqu'à ce que tu les corriges. |
| Le premier téléversement est long | Normal : les outils de la carte se téléchargent une seule fois (il faut Internet). |
| Le programme est envoyé mais rien ne se passe | Ouvre le *Schéma de câblage* et compare avec ton montage : une LED montée à l'envers (patte longue = +), un fil dans la mauvaise colonne de la platine, un GND oublié... |
| Une LED ne s'allume pas | Elle est peut-être à l'envers, ou sans résistance (elle a pu griller). Essaie-la avec le bloc *mettre la broche ... à l'état HAUT* tout seul. |
| Le buzzer ne joue qu'un seul son | Utilise un buzzer **passif** pour jouer des notes ; un buzzer actif ne fait qu'un seul son. |
| L'écran LCD reste vide | Tourne le petit potentiomètre de contraste (à l'arrière du module I2C, ou celui branché sur V0 pour un écran à 16 broches). |
| L'enregistrement du projet échoue | Vérifie que le dossier existe et que le disque a de la place, puis enregistre de nouveau, dans le même dossier ou dans un autre. Un enregistrement raté ne modifie pas le fichier déjà enregistré. Pour connaître la raison exacte (disque plein, dossier protégé, fichier ouvert ailleurs), lance Emboîte depuis un terminal : elle y est écrite. |
| Le navigateur ne s'ouvre pas ("Télécharger", "Signaler un problème") | Un message le dit. Ouvre ton navigateur toi-même et va sur github.com/Zargith/Scratch2Arduino. Sur Linux, installe `xdg-utils` pour que les liens s'ouvrent. |
| Un message dit que tes paramètres n'ont pas pu être enregistrés | Ton dossier personnel est protégé en écriture : les paramètres marchent jusqu'à la fermeture puis reviennent comme avant. Demande à un adulte de vérifier les droits du dossier. |
| "Oups, l'éditeur s'est arrêté" | Clique sur *Recommencer* : tes projets enregistrés ne sont pas touchés. Si cela recommence, envoie les détails affichés aux développeurs (voir [contribuer](../../CONTRIBUTING.md)). |
