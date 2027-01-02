# TransEmu

*English version: [README.md](README.md)*

TransEmu fait tourner **Helios 1.31** sur des **transputers T800 émulés**, sous Linux : d'un T800 seul
jusqu'à un **Parsytec MultiCluster-2/32** complet de 37 transputers. Il émule aussi sa carte graphique
**GDS-II** et ses **NCU**, les commutateurs de liens du MultiCluster-2. Il sert à compiler, lier et lancer
des programmes Helios avec le vrai compilateur Helios C 2.08, sans matériel.

| Partie | Rôle |
|---|---|
| `t4/` | l'émulateur de transputer T414/T800, un processus par transputer. C'est t4 d'Andras Pahi, d'après l'émulateur de Julian Highfield, avec des corrections pour Helios, le temps simulé, la GDS-II et les NCU |
| `hote/` | le serveur d'E/S d'Helios : il joue le rôle du PC hôte (amorçage, fichiers, console, horloge, souris et clavier de X) |
| `ncu/` | les deux NCU d'un MultiCluster-2/32-2 et le logiciel de leur NCM 3.0, imités |
| `HELIOS.SH` | lance une session Helios sur un réseau émulé |
| `installe-helios.sh` | télécharge Helios 1.31 et le prépare pour l'émulateur |
| `reseau/`, `surcouche/` | réseaux émulés et fichiers de configuration ajoutés à Helios |
| `outils/` | fenêtre de l'écran de la GDS-II, générateur de réseaux, programmes d'étalonnage |
| `exemples/ncu/` | exemples pour les NCU : réseau configuré par `ncmcfg`, mesure du débit d'un lien |

## Ce qu'il faut

Linux, `gcc`, `make`, `patch`, `curl` ou `wget`, `python3`. Pour la fenêtre de la GDS-II : `python3-tk`.

## Démarrage

    make                      # bin/t4, bin/hote, bin/ncu
    ./installe-helios.sh      # télécharge Helios 1.31 (12,6 Mo) dans helios/
    ./HELIOS.SH               # Helios sur 6 T800 ; au login, taper root
    make check                # essais, dont Helios C sous Helios sur 1 et 6 nœuds

Sous Helios, `set path=(. /helios/bin)` puis `c -o bonjour bonjour.c` compile pour le T800.
Le dossier `helios/` est le `/helios` d'Helios. `./HELIOS.SH -H DOSSIER` montre en plus un dossier du PC
comme `/home`, en lecture et écriture. Pour finir : Ctrl-C.

## Les réseaux

| Commande | Réseau |
|---|---|
| `./HELIOS.SH -un` | **un seul T800**, sans serveur de réseau ni GDS-II |
| `./HELIOS.SH` | 6 T800 : racine `00`, anneau `01`-`04` (la session est sur `01`), GDS-II `05` reliée aux quatre |
| `./HELIOS.SH -logique` | 7 T800 pour un nœud central : racine `00`, `01` relié aux quatre relais `02`-`05` par ses quatre liens, chaque relais relié à la GDS-II `06` |
| `./HELIOS.SH -grille` | les mêmes 7, plus un nœud derrière chaque relais : `07`-`10` (11 T800) |
| `./HELIOS.SH -mc2` | MultiCluster-2/32 complet : racine `b004`, grille `00`-`31`, VPU `1100`-`1300`, GDS-II `gds2` (37 T800, liens fixes) |
| `./HELIOS.SH -ncu` | les mêmes nœuds sans liens fixes : au démarrage, Helios demande son réseau au NCM émulé (`pa_c.d`) |
| `./HELIOS.SH -b004` | un premier essai sur le vrai matériel : racine `00` (B004), son lien 2 sur le lien 0 d'une TIP-VPU `01`, dont le lien 1 va au lien 0 de la GDS-II `gds2` (3 T800) |
| `./HELIOS.SH -b004g` | le même (la VPU s'appelle `vpu`), plus les 32 nœuds de grille `01`-`32` en 4 x 8 derrière le lien 1 de la racine, comme un NCM les commuterait : entrée utilisateur sur le lien 0 de `01`, lien 2 vers lien 0 vers l'est, lien 3 vers lien 1 vers le sud (36 T800, liens fixes) |

Autres options : `-f FICHIER` joue des commandes Helios puis s'arrête (une ligne `@8` attend 8 s) ;
`-m BITS` fixe la mémoire de chaque nœud (22 = 4 Mo, par défaut ; 23 = 8 Mo) ; `-n` sans fenêtre ;
`-d SECONDES` durée maximale ; `-dos` : les fichiers du PC sont vus comme sous le serveur DOS d'Helios
(fichiers texte en CR LF, `hote -d`), la bibliothèque C d'Helios se comporte alors comme sur un vrai PC
sous DOS. `./HELIOS.SH -h` les donne toutes.

`-mc2` et `-ncu` donnent à chaque nœud la mémoire de la vraie machine (sauf avec `-m`) : 2 Mo sur la
grille (MTM-2) et sur la racine `b004` (B004), 4 Mo sur les VPU (TIP-VPU), 2 Mo de DRAM sur la GDS-II. Avec
`-s`, ils tournent aussi en temps simulé aux vitesses de la vraie machine : T800 de la grille et de la
GDS-II à 25 MHz avec 5 cycles par accès mémoire, T805 des VPU à 30 MHz avec 4 cycles, T800 de la racine à
20 MHz avec 4 cycles (à confirmer), liens à 1,3 Mo/s car ils traversent un C004 du NCM (à mesurer).
Helios démarre à l'horloge du PC ; le temps simulé commence quand la console affiche `network booted`
(`T4SIMGO_TEXTE`). C'est bien plus lent que sans `-s`.

Avec `-s`, le lien de la racine vers le PC va à 350 Ko/s (`T4LIEN0_0`), la vitesse mesurée sur une vraie
B004 (3xx Ko/s). `-b004` et `-b004g` acceptent aussi `-s` : T800 de la racine à 20 MHz avec 4 cycles, T805
de la TIP-VPU à 30 MHz avec 4 cycles, T800 de la GDS-II et de la grille à 25 MHz avec 5 cycles, liens
directs à 1,7 Mo/s, liens de la grille à 1,3 Mo/s (à travers les C004) ; `-b004g` démarre d'abord à
l'horloge du PC, comme `-mc2`.

Avec `-logique` et `-grille`, Helios démarre les nœuds les uns après les autres par `02` : un programme
placé sur un nœud pas encore démarré échoue. Attendre que `ls /Cluster/10/tasks` (ou `/Cluster/06`)
réponde.

### Un seul processeur

`./HELIOS.SH -un` démarre Helios sur un T800, comme une carte seule branchée au PC (B004, par exemple).
Il n'y a pas de serveur de réseau : `/helios/etc/initrc` lance directement `login`. C'est aussi ce que
fait `installe-helios.sh` pour compiler les cartes et la commande `c`.

À la main, sans `HELIOS.SH` :

    printf 'console /window console\nrun -e /helios/bin/login login\n' > helios/etc/initrc
    bin/hote -t bin/t4 -n reseau/un.net -r helios -m 22 -R 00

### Faire son propre réseau

Un réseau a deux descriptions :

1. **Le câblage des t4**, `reseau/NOM.net`. Après la ligne `link SHM`, une ligne par nœud : son numéro,
   puis ce que touchent ses liens 0 à 3 (`n-l` : lien `l` du nœud `n` ; `-` : rien). Le nœud `1` est
   toujours l'hôte (`hote`). Le nœud `0` est la racine, reliée à l'hôte par son lien 0.
2. **La resource map d'Helios**, `NOM.rm`, compilée par `rmgen` en `NOM.map`. Les noms des processeurs
   y suivent l'ordre des nœuds du `.net`. `rmgen` n'accepte `#` qu'en première colonne et `:` entre les
   options d'un pilote.

`outils/reseau.py FICHIER.dsc` écrit les fichiers du MultiCluster-2 complet à partir d'un fichier de
topologie `.dsc` du NCM Parsytec.

## Temps simulé

Sans réglage, chaque t4 va aussi vite que le PC. En temps simulé, chaque instruction compte ses cycles
d'après les tableaux du Transputer Databook (2e éd., 1989, p. 203-208), et les timers d'Helios suivent
ce temps-là.

| Variable | Rôle |
|---|---|
| `T4MHZ` | fréquence du T800 simulé (20, 25, 30...). Absente : vitesse du PC |
| `T4MEMCYC` | cycles d'un accès à la mémoire externe (défaut 4 ; minimum du T800 : 3) |
| `T4MHZ_<n>`, `T4MEMCYC_<n>` | la même chose pour le seul nœud t4 `<n>` (son numéro `-sn`), pour des nœuds de vitesses différentes dans un même réseau. Donner aussi `T4MHZ` : un nœud sans temps simulé ne prend pas part à la synchronisation |
| `T4MEM_<n>` | mémoire du nœud t4 `<n>`, en bits (`22` : 4 Mo), à la place de `hote -m`. Chaque noyau Helios mesure lui-même sa mémoire au démarrage. Le nœud de la GDS-II a toujours 2 Mo de DRAM, plus sa VRAM |
| `T4LIEN` | débit de chaque lien en Mo/s (ex. 1.7). Absente : liens instantanés |
| `T4LIEN0` | débit du lien 0 (vers l'hôte), prioritaire sur `T4LIEN` |
| `T4LIEN<l>`, `T4LIEN<l>_<n>`, `T4LIEN_<n>` | débit du lien `<l>` de tous les nœuds, du lien `<l>` du nœud t4 `<n>` seulement, ou de tous les liens du nœud `<n>`  ; une valeur propre à un lien l'emporte sur `T4LIEN` et `T4LIEN_<n>`. Pour un lien direct qui passe par un C004 (sans NCU émulé), le régler aux deux bouts, par exemple `T4LIEN2_4=1.3` et `T4LIEN0_9=1.3` |
| `T4C004` | débit des liaisons faites par les NCU, à travers un C004 (défaut 1.3, à confirmer) |
| `T4SIMGO` | un nom de fichier : avec `T4MHZ`, le nœud tourne à l'horloge du PC tant que ce fichier n'existe pas, puis passe au temps simulé (l'horloge du transputer reste continue). Sur un grand réseau et un PC chargé, les délais d'Helios peuvent expirer en temps simulé pendant son démarrage (nœuds crus plantés) : démarrer à l'horloge du PC, mesurer en temps simulé |
| `T4SIMGO_TEXTE` | avec `T4SIMGO` : `hote` crée le fichier `T4SIMGO` quand la console d'Helios affiche ce texte (`HELIOS.SH -s` : `network booted`) |
| `T4SIMGO_TOP` | avec `T4SIMGO` et `T4GDS` : la GDS-II émulée crée le fichier `T4SIMGO` quand elle montre son image numéro `T4SIMGO_TOP` (écritures du Top of Screen du G300) |
| `T4SYNC` | avance maximale d'un nœud sur le plus lent, en µs (défaut 200 ; 0 : pas de synchronisation) |
| `T4BOOTMAX` | attente maximale d'un nœud pour son code de boot, en secondes (défaut : sans limite ; dans un grand réseau, un nœud éloigné peut attendre plusieurs minutes le serveur réseau d'Helios) |
| `T4SIMPROF` | fichier du profil des cycles par instruction |
| `T4PCPROF` | préfixe des profils par adresse (`.pc`, `.mem`) ; `T4PCPROFSNAP` : un instantané toutes les 10 s simulées |
| `T4SIMDBG` | une ligne par seconde simulée, avec l'état des liens |

`HELIOS.SH -t MHZ -c CYCLES -l MOS` pose les trois premières. Sur 37 nœuds, l'amorçage en temps simulé
échoue (les délais d'Helios expirent) : `HELIOS.SH` refuse `-t` avec `-mc2` et `-ncu`, et `-s` démarre
d'abord à l'horloge du PC.

Ne sont pas modélisés : le recouvrement de la FPU et du processeur (les temps du flottant s'additionnent),
le refresh de la DRAM, le temps de réponse du PC hôte. Le modèle n'est pas étalonné sur du vrai matériel :
`outils/etalonnage/banc.c`, lancé sous Helios sur un vrai T800 et dans l'émulateur, sert à le comparer,
avec `debit.c` (écriture de 1 Mo vers le PC) et `lecture.c` (lecture de blocs de 2 Ko à des places au
hasard, comme DOOM lit ses lumps).

## GDS-II émulée

Le nœud désigné par `T4GDSNODE` devient une carte Parsytec GDS-II : un T800 avec 2 Mo de DRAM, 2 Mo de
VRAM à partir de `0x80200000`, et un INMOS G300. L'image est écrite dans `$T4GDS/gds.ppm` au plus `T4GDSHZ`
fois par seconde (5 par défaut), et `outils/ecran.py` l'affiche dans une fenêtre. Avec `T4GDSSEQ=1`, une
image numérotée est écrite à chaque changement de page.

- Rendu en 8 bits par pixel seulement ; ni l'entrée Event (VBLANK) ni la contention de la VRAM.
- Helios doit voir 2 Mo sur ce nœud : `memory 2097152` dans la resource map.
- **X Window** : `startx` au prompt d'Helios lance le serveur X d'Helios sur la GDS-II, `twm`, `xclock` et
  `xterm`. La souris et le clavier de la fenêtre passent par `hote -X`.
- **Taille de la fenêtre** : la fenêtre se redimensionne. L'image est agrandie du plus grand facteur entier
  qui tienne (pixels nets) et centrée. Au départ, le facteur est le plus grand qui tienne dans les trois
  quarts de l'écran (2 ou 3 sur un écran 4K) ; `ECRANZOOM=N ./HELIOS.SH` le fixe.
- La console d'Helios prend la taille du terminal où tourne `HELIOS.SH` (80 x 25 sans terminal) :
  `network monitor` s'en sert.

## NCU émulés

`ncu` imite les deux NCU d'un MultiCluster-2/32-2 et leur logiciel, le NCM 3.0, d'après le manuel du
NCM. Ce n'est pas le programme de Parsytec, et aucun de ses binaires n'est utilisé. Les liaisons sont
faites au démarrage, par Helios (`pa_c.d`, option `-ncu`) ou par `ncmcfg` (dépôt
[Parsytec-Transputers-Tools](https://github.com/RetroTransputers/Parsytec-Transputers-Tools), voir
`exemples/ncu/n3.initrc`). `NCUJOURNAL=1` affiche ce que fait le NCM.

- Le câblage est dans `reseau/mc2ncu.ncu` : la racine a son lien 2 sur l'entrée utilisateur 1 et son lien 3
  sur ConfigIn.
- Imité : ConfigIn en mode non interactif (commandes 11, 12, 14, 17, 18, 20-23, 35, 99) et les écrans S, R
  et Q du moniteur ; l'entrée utilisateur (sonnerie par le reset, demandes 0, 1, 3 et 5).
- Pas imité : la demande 7, l'allocation au hasard, les autres écrans du moniteur, le chargement du NCM.
  Le vrai NCM choisit les processeurs au hasard ; ici, le numéro logique p donne le processeur p - 1.
- `ncu` calcule les canaux avec le code de `ncmcfg` : leur accord ne prouve pas la table des canaux.

## Le serveur `hote`

| Option | Rôle |
|---|---|
| `-r DOSSIER` | racine d'Helios, vue comme `/helios` (obligatoire) |
| `-t T4` | chemin de t4 |
| `-n RESEAU` | fichier `.net` |
| `-m BITS` | mémoire de chaque nœud (2^BITS octets) |
| `-R NOM` | nom du processeur racine, celui de la resource map |
| `-H DOSSIER` | dossier du PC vu comme `/home` |
| `-X TUBE` | souris et clavier de X (`/mouse`, `/keyboard`), lus dans un tube nommé |
| `-N NCU -C CABLAGE` | lance les NCU émulés avec ce câblage |
| `-T SECONDES` | durée maximale ; `-i SECONDES` : délai de fin |
| `-v` | journal ; `-d` : fichiers texte MS-DOS (CR LF) |

Sur l'entrée standard, une ligne `@8` fait attendre 8 secondes. Les noms de fichiers ignorent la casse,
et un nom long retrouve un nom DOS raccourci (`socket.conf` → `socket.con`).

## Limites

- Les liens sont en mémoire partagée, sur un seul PC. Pas d'Ethernet ni de SCSI émulés.
- Ctrl-C n'est pas transmis à Helios ; une seule console.
- Sans temps simulé, les temps mesurés sous Helios ne valent rien pour le vrai matériel.
- Un démarrage d'Helios sur plusieurs nœuds échoue parfois (« Exec format error », « bad Icode ») : le relancer.

## Helios

TransEmu ne contient pas Helios. `installe-helios.sh` télécharge la distribution complète d'Helios 1.31
sur l'archive transputer de Ram Meenakshisundaram
([transputer.classiccmp.org](http://transputer.classiccmp.org/helios.htm), où Helios est annoncé
« now freely distributable »), vérifie sa somme SHA-256, puis ajoute la configuration de `surcouche/` :

- les resource maps des réseaux émulés, compilées par `rmgen` sous Helios ;
- connexion `root` au lieu du mode `single_user` ;
- X Window sur la GDS-II (`etc/newXrc`, `startx`) ;
- une commande `c` qui compile pour le T800 par défaut (celle d'origine vise le T414), écrite en C et
  compilée sous Helios ; le pilote d'origine est gardé en `bin/cdriver`.

Les sources d'Helios, dont les pilotes Parsytec (`pa_c.d`, `pa_ra.d`), sont publiées sous GPL v3 par le
projet [Helios-NG](https://github.com/axelmuhr/Helios-NG).

## Licences

| Fichiers | Licence |
|---|---|
| `t4/`, fichiers d'origine (`p.c`, `main.c`, `netcfg.c`, `processor.h`... y compris nos retouches) | BSD à 4 clauses de Julian Highfield (`t4/COPYRIGHT`) |
| `t4/cycles.*`, `t4/gds.*`, `t4/ncu_t4.*`, `ncu/`, scripts, `outils/`, `surcouche/`, `exemples/`, `tests/` | MIT (`LICENSE`) |
| `hote/` | GPL v3 (`hote/COPYING`) : écrit d'après le serveur d'Helios-NG |
| fichiers mathématiques de `t4/` (`e_*.c`, `s_*.c`, `w_*.c`, `k_standard.c`) | mention de Sun Microsystems dans chaque fichier |

This product includes software developed by Julian Highfield.

t4 et `hote` sont deux programmes séparés, qui ne se parlent que par mémoire partagée. La licence de
Highfield n'est pas compatible avec la GPL : ne pas les lier ensemble.

## Remerciements

- Julian Highfield, auteur de l'émulateur de transputer d'origine (1993-1996).
- Andras Pahi, pour t4 V1.6a ([github.com/pahihu/t4](https://github.com/pahihu/t4)), base de `t4/` : le
  premier commit de ce dépôt reprend ses fichiers sans modification.
- Perihelion Software, pour Helios ; Axel Muhr, pour Helios-NG.
- Ram Meenakshisundaram, pour son archive transputer.

Contributeur : Damien Carlier.
