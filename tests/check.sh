#!/bin/sh
# tests/check.sh : appele par make check. Licence MIT (fichier LICENSE).
cd "$(dirname "$0")/.." || exit 1
echec=0
ok() { echo "ok   $1"; }
ko() { echo "ECHEC $1"; echec=$((echec+1)); }

for s in HELIOS.SH installe-helios.sh tests/check.sh; do
  sh -n "$s" && ok "syntaxe $s" || ko "syntaxe $s"; done
for p in outils/*.py; do
  python3 -I -c "import ast,sys; ast.parse(open(sys.argv[1]).read())" "$p" && ok "syntaxe $p" || ko "syntaxe $p"; done
python3 -I -B tests/ecran_test.py && ok "ecran.py : agrandissement et souris" || ko "ecran.py : agrandissement et souris"
for b in t4 hote ncu; do [ -x bin/$b ] && ok "bin/$b" || ko "bin/$b"; done
bin/hote 2>&1 | grep -q racine_helios && ok "hote : message sans -r" || ko "hote : message sans -r"

attendu="BONJOUR 57665"     # 1000 x 1,5^10 (voir bonjour.c)
if [ -f helios/etc/six.map ]; then
  out=$(./HELIOS.SH -un -d 300 -H tests -f tests/bonjour1.cmd 2>&1 | tr -d '\r')
  echo "$out" | grep -q "$attendu" && ok "Helios sur 1 noeud : Helios C et execution" ||
    { ko "Helios sur 1 noeud"; echo "$out" | tail -20; }
  out=$(./HELIOS.SH -n -d 300 -H tests -f tests/bonjour.cmd 2>&1 | tr -d '\r')
  n=$(echo "$out" | grep -c "$attendu")
  [ "$n" -ge 2 ] && ok "Helios sur 6 noeuds : Helios C, execution locale et sur le noeud 04" ||
    { ko "Helios sur 6 noeuds ($n/2)"; echo "$out" | tail -20; }
else
  echo "(Helios absent : ./installe-helios.sh pour l'essai sous Helios)"
fi
[ $echec = 0 ] && echo "check : tout est bon" || { echo "check : $echec echec(s)"; exit 1; }
