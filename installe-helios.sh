#!/bin/sh
# installe-helios.sh -- prepare le dossier helios/ de TransEmu : Helios 1.31
# tel que le publie l'archive de Ram Meenakshisundaram, plus la configuration
# de l'emulateur (cartes du reseau, X sur la GDS-II, compilateur pour le T800).
#
#   ./installe-helios.sh                    telecharge l'archive, puis installe
#   ./installe-helios.sh helios-1.31.tar.gz installe depuis une copie locale
#   ./installe-helios.sh -f ...             remplace un dossier helios/ existant
#
# Source : http://transputer.classiccmp.org/helios.htm (« Helios 1.3.1 Full
# Production Distribution », Helios y est annonce « now freely distributable »).
# TransEmu ne redistribue pas Helios : ce script le prend chez l'utilisateur.
#
# Licence MIT (fichier LICENSE).

URL=http://www.classiccmp.org/transputer/software/oses/helios/helios-1.3.1/helios-1.31.tar.gz
SHA256=6970608ec4c9faed903ab548ac1111f1b67300de73f1a49887aa2745d58b67de

ICI=$(cd "$(dirname "$0")" && pwd)
force=0
[ "$1" = -f ] && { force=1; shift; }
archive=$1
H=$ICI/helios

if [ -e "$H" ] && [ $force = 0 ]; then
  echo "$H existe deja : ./installe-helios.sh -f pour le remplacer" >&2; exit 2
fi
for b in t4 hote; do
  [ -x "$ICI/bin/$b" ] || { echo "bin/$b absent : lancer make d'abord" >&2; exit 2; }
done

somme() { if command -v sha256sum >/dev/null; then sha256sum "$1" | cut -d' ' -f1
          else shasum -a 256 "$1" | cut -d' ' -f1; fi; }

if [ -z "$archive" ]; then
  mkdir -p "$ICI/telechargements"
  archive=$ICI/telechargements/helios-1.31.tar.gz
  if [ ! -f "$archive" ]; then
    echo "Telechargement de $URL (12,6 Mo)"
    if command -v curl >/dev/null; then curl -f -L -o "$archive.part" "$URL"
    else wget -O "$archive.part" "$URL"; fi || { rm -f "$archive.part"; echo "echec du telechargement" >&2; exit 1; }
    mv "$archive.part" "$archive"
  fi
fi
[ -f "$archive" ] || { echo "pas de fichier $archive" >&2; exit 2; }
s=$(somme "$archive")
if [ "$s" != "$SHA256" ]; then
  echo "ATTENTION : somme SHA-256 inattendue pour $archive" >&2
  echo "  attendue $SHA256" >&2
  echo "  trouvee  $s" >&2
  echo "Ce n'est pas l'archive essayee avec TransEmu : arret." >&2; exit 1
fi

tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
echo "Extraction"
tar -xzf "$archive" -C "$tmp" || exit 1
[ -d "$tmp/1.31/bin" ] || { echo "archive inattendue (pas de 1.31/bin)" >&2; exit 1; }
rm -rf "$H"
mv "$tmp/1.31" "$H" || exit 1

echo "Configuration pour l'emulateur"
S=$ICI/surcouche
# cartes des reseaux emules (six noeuds, MC2 complet, MC2 avec NCU,
# noeud de logique central)
cp "$S"/etc/*.rm "$H/etc/"
# shell de root : X dans le chemin, startx
{ sed 's|^set path=( . /helios/local/bin /helios/bin )|set path=( . /helios/local/bin /helios/bin /helios/bin/X11 )|' \
    "$H/users/root/cshrc"
  echo 'alias startx source /helios/startx'; } > "$H/users/root/.cshrc"
# X Window sur la GDS-II emulee : 1024 x 768, pilote newgds2.d, 3 boutons
patch -s -o "$H/etc/newXrc" "$H/local/xsrc/devices/newxrc" < "$S/correctifs/newXrc.diff" || exit 1
mv "$H/startx" "$H/startx.org"
cp "$S/startx" "$H/startx"
# c : le pilote du compilateur, mais pour le T800 par defaut (l'original vise le T414)
mkdir -p "$H/local/src"
cp "$S/local/src/c.c" "$H/local/src/"
mv "$H/bin/c" "$H/bin/cdriver"
cp "$H/bin/cdriver" "$H/bin/c"     # remplace ci-dessous, sous Helios

# Sous Helios, sur un seul T800 emule : cartes compilees par rmgen, et la
# nouvelle commande c compilee par Helios C.
echo "Premier demarrage d'Helios (une minute environ) : rmgen et c"
# un seul noeud, sans serveur de reseau (cas 4 de l'initrc d'origine)
printf 'console /window console\nrun -e /helios/bin/login login\n' > "$H/etc/initrc"
{ printf '@12\nroot\n@3\n'
  echo 'set path=(. /helios/bin)'
  echo 'cd /helios/etc'
  echo 'rmgen six'
  echo 'rmgen mc2'
  echo 'rmgen mc2ncu'
  echo 'rmgen mc2cfg'
  echo 'rmgen logic7'
  echo 'rmgen logic11'
  echo 'rmgen b004'
  echo 'rmgen b004g'
  echo 'cd /helios/local/src'
  echo 'cdriver -T8 -o /helios/local/src/c c.c'
  echo 'echo PREPARATION FINIE'
  echo '@2'
} | "$ICI/bin/hote" -t "$ICI/bin/t4" -n "$ICI/reseau/un.net" -r "$H" -m 22 -R 00 -T 600 > "$tmp/journal" 2>&1
ok=1
for m in six mc2 mc2ncu mc2cfg logic7 logic11 b004 b004g; do [ -s "$H/etc/$m.map" ] || { echo "rmgen : $m.map absent" >&2; ok=0; }; done
if [ -s "$H/local/src/c" ]; then mv "$H/local/src/c" "$H/bin/c"
else echo "Helios C : c absent" >&2; ok=0; fi
# ensuite, plusieurs utilisateurs : login root, une session par noeud
sed 's/^single_user/#single_user/' "$H/etc/nsrc" > "$tmp/nsrc" && cp "$tmp/nsrc" "$H/etc/nsrc"
if [ $ok = 0 ]; then
  cp "$tmp/journal" "$ICI/installe-helios.log"
  echo "Echec : journal dans installe-helios.log" >&2; exit 1
fi
echo "Helios pret dans $H. Lancer : ./HELIOS.SH"
