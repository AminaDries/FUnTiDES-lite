#!/bin/bash
# Etudes du RLE (taux par snapshot, ordre des noeuds, difference entre snapshots).
# Par defaut en taille M. Test rapide sur le petit cas :
#   N=20 INTERVAL=5 TIMEMAX=0.6 bash benchmark/etude_rle.sh
set -euo pipefail

EXE="${EXE:-build-release/bin/semproxy}"
N="${N:-100}"
INTERVAL="${INTERVAL:-50}"
TIMEMAX="${TIMEMAX:-1.5}"
OUT="benchmark/results/etude_rle_${N}_$(date +%Y%m%d_%H%M)"
DATA="${DATA:-/tmp/etude_rle_$N}"

[ -x "$EXE" ] || { echo "Executable introuvable : $EXE"; exit 1; }
mkdir -p "$OUT"; rm -rf "$DATA"; mkdir -p "$DATA"

{
  echo "date : $(date '+%Y-%m-%d %H:%M')"
  echo "commit : $(git rev-parse HEAD) ($(git branch --show-current))"
  echo "GPU : $(nvidia-smi --query-gpu=name,memory.total,driver_version --format=csv,noheader 2>/dev/null || echo aucun)"
  echo "taille : $N^3, timemax : $TIMEMAX, intervalle : $INTERVAL"
} | tee "$OUT/machine.txt"

lancer() {
  local dossier=$1; shift
  echo "=== $dossier ==="
  "$EXE" --ex "$N" --ey "$N" --ez "$N" --timemax "$TIMEMAX" --no-seismos --quiet \
    --snapshots --snap-interval "$INTERVAL" --snap-folder "$DATA/$dossier" "$@" > /dev/null
}

lancer d_bin    --snap-format bin
lancer d_binrle --snap-format bin --snap-rle
lancer d_q8     --snap-format q8
lancer d_q8rle  --snap-format q8 --snap-rle
lancer d_q16    --snap-format q16
lancer d_q16rle --snap-format q16 --snap-rle

echo "=== taux du RLE par snapshot ==="
python3 analysis/taux_rle.py bin q8 q16 --racine "$DATA" \
  --out "$OUT/taux_rle.csv" --png "$OUT/taux_rle.png"

echo "=== ordre des noeuds ==="
python3 analysis/ordre_noeuds.py "$DATA/d_q8"  --coords "$DATA/d_q8/coords.bin"  --out "$OUT/ordre_q8.csv"
python3 analysis/ordre_noeuds.py "$DATA/d_q16" --coords "$DATA/d_q16/coords.bin" --out "$OUT/ordre_q16.csv"

echo "=== difference entre snapshots ==="
python3 analysis/delta_rle.py "$DATA/d_bin" --out "$OUT/delta.csv"

rm -rf "$DATA"
echo "Termine : $OUT"
