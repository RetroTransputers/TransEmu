#!/bin/sh
# HELIOS.SH -- Helios 1.31 sur un MC2 emule : 6 T800 dont une GDS-II, ou le MC2 complet.
#
#   ./HELIOS.SH                  session interactive (repondre root au login)
#   ./HELIOS.SH -mc2             la meme chose sur le MC2 complet (37 T800, DOOM3X10),
#                                avec la memoire du vrai MC2 (voir plus bas)
#   ./HELIOS.SH -ncu             le MC2 complet avec ses NCU emules : Helios demande
#                                son reseau au NCM au demarrage (pa_c.d)
#   ./HELIOS.SH -un              un seul T800, sans serveur de reseau ni GDS-II
#   ./HELIOS.SH -b004            3 T800 : racine 00 (B004, T800-20, 2 Mo), lien 2 vers
#                                le lien 0 de 01 (TIP-VPU, T805-30, 4 Mo), lien 1 vers
#                                le lien 0 de la GDS-II gds2 (premier essai reel)
#   ./HELIOS.SH -b004g           -b004 (VPU nommee vpu), plus la grille 01-32 en 4 x 8
#                                derriere le lien 1 de la racine (USER1), liens fixes
#                                comme un NCM les commuterait (maillage 4 x 8)
#   ./HELIOS.SH -logique         7 T800 : noeud de logique central 01, relais 02-05,
#                                GDS-II 06 reliee aux quatre relais
#   ./HELIOS.SH -grille          11 T800 : -logique, plus un noeud derriere chaque
#                                relais (07-10)
#   ./HELIOS.SH -doom            DOOM demo3 en 4 bandes, affiche par la GDS-II,
#                                empreinte de chaque image dans helios/doom/gds.log ;
#                                avec -logique : le jeu sur 01, le rendu sur 02-05
#                                (helios/doom/gds/logic4.cdl) ; avec -grille : le
#                                rendu sur 02-05 et 07-10 (gds/logic8.cdl)
#   ./HELIOS.SH -doomfps         la meme chose sans empreinte (pour mesurer la vitesse)
#   ./HELIOS.SH -f COMMANDES     joue un fichier de commandes Helios, puis s'arrete
# Options :
#   -dos          fichiers du PC vus comme sous le serveur DOS d'Helios (texte en CR LF)
#   -t MHZ        temps simule a MHZ (ex. 25) au lieu de la vitesse du PC (sans -mc2 ni -ncu)
#   -s            avec -mc2 ou -ncu : temps simule aux vitesses du vrai MC2 (voir plus bas).
#                 Helios demarre a l'horloge du PC ; le temps simule commence quand
#                 la console affiche « network booted ». Bien plus lent
#   -c CYCLES     cycles par acces memoire en temps simule (defaut 4)
#   -l MOS        debit des liens en Mo/s en temps simule (ex. 1.7)
#   -m BITS       memoire de chaque noeud : 22 = 4 Mo (defaut), 23 = 8 Mo
#   -n            pas de fenetre pour l'ecran de la GDS-II
#   -d SECONDES   duree maximale (defaut : illimitee en interactif)
#   -H DOSSIER    dossier du PC partage avec Helios, qui le voit comme /home
#                 (lecture et ecriture). Sans -H : aucun partage
#
# X Window sur la GDS-II : taper startx au prompt d'Helios (tous les reseaux sauf -un).
#
# Reseau -mc2 (reseau/mc2.net, helios/etc/mc2.rm), d'apres DOOM3X10.DSC :
#   b004 racine (le PC), 00-31 grille, 1100 1200 1300 VPU, gds2 la GDS-II
# Reseau -ncu (reseau/mc2ncu.net et .ncu, helios/etc/mc2ncu.rm) : les memes noeuds,
#   sans cablage fixe. NCUJOURNAL=1 ./HELIOS.SH -ncu montre ce que fait le NCM.
# -mc2 et -ncu prennent la memoire du vrai MC2 (sauf avec -m) : 2 Mo sur la grille
#   00-31 (MTM-2), 4 Mo sur les VPU 1100-1300 (TIP-VPU), 2 Mo de DRAM sur la GDS-II,
#   2 Mo sur la racine b004 (B004). Avec -s, les vitesses : grille et GDS-II T800 a
#   25 MHz, 5 cycles par acces memoire ; VPU T805 a 30 MHz, 4 cycles ; racine T800 a
#   20 MHz, 4 cycles (a confirmer) ; liens a 1,3 Mo/s, car ils traversent un C004 du
#   NCM (deduit de INMOS TN19 ; a mesurer).
#
# Reseaux -logique et -grille (reseau/logic7.net et logic11.net, helios/etc/logic7.rm
#   et logic11.rm) : /Cluster/00 racine (le PC sur son lien 0, reliee a 02 par son
#   lien 1) ; 01 relie a 02-05 par ses 4 liens ; 02-05 relies a 01 par leur lien 0
#   et a la GDS-II 06 par leur lien 1 ; avec -grille, 07 sur le lien 3 de 02 et
#   08-10 sur le lien 2 de 03-05. Helios demarre 01-10 les uns apres les autres
#   par 02 : attendre que « ls /Cluster/10/tasks » reponde.
# Reseau normal (reseau/six.net, helios/etc/six.rm) :
#   /Cluster/00      racine, le PC sur son lien 0 (le shell)
#   /Cluster/01-04   anneau par les liens 2 et 3 (la session est sur 01)
#   /Cluster/05      GDS-II : T800, 2 Mo de DRAM, 2 Mo de VRAM, G300,
#                    reliee aux quatre par leur lien 1
# L'ecran de la GDS-II s'affiche dans une fenetre ; la derniere image reste dans
# ecran/gds.ppm.
# Les fichiers ecrits sous Helios dans /helios vont dans le dossier helios/,
# ceux ecrits dans /home dans le dossier donne par -H.
#
# Copyright (c) 2026 Damien Carlier. Licence MIT (fichier LICENSE).

ICI=$(cd "$(dirname "$0")" && pwd)
mode=interactif; cmds=; net=six; mem=22; fenetre=1; duree=; maison=; simule=; memdonnee=; dos=
unset T4MHZ T4MEMCYC T4LIEN T4C004
while [ $# -gt 0 ]; do
  case $1 in
    -un) net=un; fenetre=0; shift;;
    -mc2) net=mc2; shift;;
    -ncu) net=mc2ncu; shift;;
    -b004) net=b004; shift;;
    -b004g) net=b004g; shift;;
    -dos) dos=-d; shift;;
    -logique) net=logic7; shift;;
    -grille) net=logic11; shift;;
    -doom) mode=doom; mem=23; opt='"-framelog /helios/doom/gds.log"'; shift;;
    -doomfps) mode=doom; mem=23; opt='"-f"'; shift;;
    -f) mode=fichier; cmds=$2; shift 2;;
    -t) export T4MHZ=$2; shift 2;;
    -s) simule=1; shift;;
    -c) export T4MEMCYC=$2; shift 2;;
    -l) export T4LIEN=$2; shift 2;;
    -m) mem=$2; memdonnee=1; shift 2;;
    -n) fenetre=0; shift;;
    -d) duree=$2; shift 2;;
    -H) [ $# -ge 2 ] || { echo "-H : donner un dossier, ex. -H ~/partage-helios" >&2; exit 2; }
        maison=$2; shift 2;;
    -h|--help) sed -n '2,/^# Copyright/p' "$0" | sed '$d'; exit 0;;
    *) echo "option inconnue : $1 (./HELIOS.SH -h)" >&2; exit 2;;
  esac
done
[ "$mode" = fichier ] && [ ! -f "$cmds" ] && { echo "pas de fichier $cmds" >&2; exit 2; }
for b in t4 hote ncu; do [ -x "$ICI/bin/$b" ] || { echo "bin/$b absent : lancer make" >&2; exit 2; }; done
[ -f "$ICI/helios/etc/six.map" ] || { echo "Helios absent : lancer ./installe-helios.sh" >&2; exit 2; }
[ $net = un ] || [ -f "$ICI/helios/etc/$net.map" ] ||
  { echo "carte helios/etc/$net.map absente : relancer ./installe-helios.sh" >&2; exit 2; }
[ "$mode" = doom ] && [ ! -d "$ICI/helios/doom" ] &&
  { echo "-doom : pas de dossier helios/doom (DOOM compile sous Helios, a fournir)" >&2; exit 2; }

[ $net = un ] && [ "$mode" = doom ] && { echo "-doom demande la GDS-II : enlever -un" >&2; exit 2; }
case $net in mc2*) [ "$mode" = doom ] &&
  { echo "-doom et -doomfps ne marchent pas sur le MC2 complet : enlever -mc2 ou -ncu" >&2; exit 2; };; esac
cdl=gds/doom4.cdl
case $net in logic7) cdl=gds/logic4.cdl;; logic11) cdl=gds/logic8.cdl;; esac
[ "$mode" = doom ] && [ ! -f "$ICI/helios/doom/$cdl" ] &&
  { echo "-doom : pas de helios/doom/$cdl" >&2; exit 2; }

case $net in mc2*) [ -n "$T4MHZ" ] &&
  { echo "-t ne marche pas sur le MC2 complet : -s donne le temps simule aux vitesses du MC2" >&2; exit 2; };;
  b004*) ;;
  *) [ -n "$simule" ] && { echo "-s demande -mc2, -ncu, -b004 ou -b004g (ailleurs : -t MHZ -c CYCLES -l MOS)" >&2; exit 2; };; esac

if [ -n "$maison" ]; then
  [ -d "$maison" ] || { echo "-H : pas de dossier $maison (le creer d'abord : mkdir)" >&2; exit 2; }
  maison=$(cd "$maison" && pwd -P)
  echo "Dossier partage : $maison = /home sous Helios (lecture et ecriture)"
  case "$(cd "$HOME" 2>/dev/null && pwd -P)/" in "${maison%/}"/*)
    echo "ATTENTION : il contient tout votre dossier personnel, cles et mots de passe compris." >&2;; esac
else echo "Aucun dossier du PC partage (option -H DOSSIER pour en donner un)"; fi

ncu=; attente=12
case $net in
  un)  noeud=1;  gds=;     pc=00;   ns=;;
  six) noeud=6;  gds=05;   pc=00;   ns=startns;;
  logic*) noeud=7; gds=06;   pc=00;   ns=startns;;
  mc2*) noeud=37; gds=gds2; pc=b004; ns=startns.64;;    # startns : 20 processeurs au plus
  b004) noeud=3; gds=gds2; pc=00; ns=startns;;
  b004g) noeud=3; gds=gds2; pc=00; ns=startns.64;;
esac
if [ $net = un ]; then   # un noeud : pas de serveur de reseau, login directement
  printf 'console /window console\nrun -e /helios/bin/login login\n' > "$ICI/helios/etc/initrc"
else
  printf 'console /window console\nrun -e /helios/bin/%s startns -r /helios/etc/%s.map\nwaitfor /sm\nrun -e /helios/bin/newuser newuser\n' \
    $ns $net > "$ICI/helios/etc/initrc"
fi
echo "set gds=$gds" > "$ICI/helios/etc/gdsnode"

mkdir -p "$ICI/ecran"
# image en memoire (/dev/shm) pendant la seance : elle est reecrite 20 fois par seconde
if [ -d /dev/shm ] && [ -w /dev/shm ]; then tmp=$(mktemp -d /dev/shm/helios-emu.XXXXXX) || exit 1
else tmp=$(mktemp -d) || exit 1; fi
export T4GDS="$tmp" T4GDSNODE=$noeud T4GDSHZ=20
[ $net = un ] && unset T4GDS T4GDSNODE
[ $net = mc2ncu ] && { ncu=1; attente=20; }
# Le vrai MC2 (reseaux mc2 et mc2ncu, noeuds t4 : 0 racine b004, 2-33 grille 00-31,
# 34-36 VPU 1100-1300, 37 GDS-II) : memoire, et avec -s vitesses et liens
case $net in mc2*)
  if [ -z "$memdonnee" ]; then
    mem=21; for n in 34 35 36; do export T4MEM_$n=22; done
  fi
  if [ -n "$simule" ]; then
    export T4MHZ=25 T4MEMCYC=5 T4LIEN=1.3 T4C004=1.3
    for n in 34 35 36; do export T4MHZ_$n=30 T4MEMCYC_$n=4; done
    export T4MHZ_0=20 T4MEMCYC_0=4 T4LIEN0_0=0.35   # B004 vers le PC : 3xx Ko/s mesures
    export T4SIMGO=$tmp/simgo T4SIMGO_TEXTE="network booted"
    echo "Temps simule aux vitesses du MC2 apres le demarrage d'Helios (\"network booted\")"
  fi;;
# Reseau -b004 (noeuds t4 : 0 racine B004, 2 TIP-VPU 01, 3 GDS-II) :
# B004 a 2 Mo, VPU a 4 Mo ; avec -s, racine T800-20, VPU T805-30 a 4 cycles,
# GDS-II a 25 MHz et 5 cycles, liens directs a 1,7 Mo/s, lien de la B004 vers le PC
# a 350 Ko/s (3xx Ko/s mesures sur une vraie B004)
b004)
  [ -z "$memdonnee" ] && export T4MEM_0=21
  if [ -n "$simule" ]; then
    export T4MHZ=25 T4MEMCYC=5 T4LIEN=1.7 T4MHZ_0=20 T4MEMCYC_0=4 T4MHZ_2=30 T4MEMCYC_2=4 T4LIEN0_0=0.35
    echo "Temps simule aux vitesses de la B004, de la VPU et de la GDS-II"
  fi;;
# Reseau -b004g (noeuds t4 : 0 racine, 2 vpu, 3 gds2, 4-35 grille 01-32) : grille a 2 Mo ;
# avec -s, la grille a 25 MHz, ses liens a travers les C004 (1,3 Mo/s), le reste
# comme -b004 ; temps simule apres le demarrage d'Helios, comme -mc2 -s
b004g)
  if [ -z "$memdonnee" ]; then mem=21; export T4MEM_2=22; fi
  if [ -n "$simule" ]; then
    export T4MHZ=25 T4MEMCYC=5 T4LIEN=1.3 T4C004=1.3 T4MHZ_0=20 T4MEMCYC_0=4 T4MHZ_2=30 T4MEMCYC_2=4
    export T4LIEN0_0=0.35 T4LIEN2_0=1.7 T4LIEN0_2=1.7 T4LIEN1_2=1.7 T4LIEN0_3=1.7
    export T4SIMGO=$tmp/simgo T4SIMGO_TEXTE="network booted"
    echo "Temps simule aux vitesses de la B004, de la VPU, de la GDS-II et de la grille apres le demarrage d'Helios (\"network booted\")"
  fi;;
esac
reseau=$tmp/reseau; tube=$tmp/tube
cp "$ICI/reseau/$net.net" "$reseau"
mkfifo "$tube"
voir=
fin() { [ -n "$voir" ] && kill "$voir" 2>/dev/null; [ -f "$tmp/gds.ppm" ] && cp "$tmp/gds.ppm" "$ICI/ecran/"
  rm -rf "$tmp"; }
trap fin EXIT
trap 'exit 130' INT TERM

sans_fenetre() { [ $net = un ] || export T4GDS="$ICI/ecran" T4GDSHZ=5; }   # image dans ecran/, 5 fois par seconde

# Fenetre de l'ecran : python3 et tkinter (paquet python3-tk sous Mint).
if [ $fenetre = 1 ]; then
  if python3 -c 'import tkinter' 2>/dev/null && [ -n "$DISPLAY$WAYLAND_DISPLAY" ]; then
    python3 "$ICI/outils/ecran.py" "$tmp" "$tube" &
    voir=$!
  else
    echo "(pas de fenetre : installer python3-tk, ou ouvrir ecran/gds.ppm)" >&2
    sans_fenetre
  fi
else sans_fenetre; fi

lance() { "$ICI/bin/hote" ${dos:-} -t "$ICI/bin/t4" -n "$reseau" -r "$ICI/helios" ${maison:+-H "$maison"} -m "$mem" -X "$tube" -R $pc \
  ${ncu:+-N "$ICI/bin/ncu" -C "$ICI/reseau/$net.ncu"} ${duree:+-T $duree} "$@"; }
case $mode in
  interactif)
    case $net in un) n=1;; six) n=6;; logic7) n=7;; logic11) n=11;; mc2*) n=37;; b004) n=3;; b004g) n=36;; esac
    echo "Helios sur $n T800 emules. Au login, taper : root    (pour finir : Ctrl-C)"
    [ $net = un ] || echo "X Window sur la GDS-II : taper ensuite  startx"
    lance -i 1e9;;
  fichier)
    { printf "@$attente\nroot\n@3\n"; cat "$cmds"; } | lance;;
  doom)
    { printf '@12\nroot\n@3\n'
      echo 'set path=(. /helios/bin)'
      echo 'cd /helios/doom'
      # -logique et -grille : les noeuds demarrent les uns apres les autres
      case $net in logic*) for p in 01 02 03 04 05 06 07 08 09 10; do
        [ $net = logic7 ] && [ $p -gt 6 ] && break; echo "ls /Cluster/$p/tasks"; done;; esac
      echo "cdl -o doom4 $cdl $opt \"-vtime\""
      echo 'set cdl'
      echo 'doom4'
    } | lance
    if [ -n "$voir" ] && kill -0 "$voir" 2>/dev/null; then
      echo "Derniere image dans la fenetre : la fermer pour finir."
      wait "$voir"; voir=
    fi;;
esac
