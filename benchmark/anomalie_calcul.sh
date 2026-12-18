#!/usr/bin/env bash
# Pourquoi le calcul est-il plus rapide AVEC snapshots que SANS ? (retour TP1)
#
# Hypothese a tester : pendant l'ecriture des snapshots, le GPU est au repos, il
# chauffe moins et garde une frequence plus haute pendant les pas de calcul.
# Le script alterne les deux modes (pour ecarter un effet de l'ordre des runs) et
# enregistre en parallele la frequence, la temperature, la puissance et
# l'utilisation du GPU avec nvidia-smi (toutes les 100 ms).
#
# Usage : bash benchmark/anomalie_calcul.sh build-release/bin/semproxy 100 3
#         (executable, elements par cote, nombre de paires de runs)
set -euo pipefail

EXE=${1:?executable semproxy}
EX=${2:-100}
PAIRES=${3:-3}
OUT=benchmark/results/anomalie_calcul_$(date +%Y%m%d_%H%M)
TMP=$(mktemp -d)
mkdir -p "$OUT"

# un run de chauffe, non mesure
"$EXE" --ex "$EX" --ey "$EX" --ez "$EX" --timemax 1.5 --no-seismos --quiet > /dev/null

for paire in $(seq 1 "$PAIRES"); do
  # on alterne l'ordre : sans puis avec, puis avec puis sans...
  if (( paire % 2 )); then ordre="sans avec"; else ordre="avec sans"; fi
  for mode in $ordre; do
    tag="${mode}_run${paire}"
    nvidia-smi --query-gpu=timestamp,clocks.sm,clocks.mem,temperature.gpu,power.draw,utilization.gpu \
               --format=csv,noheader,nounits -lms 100 > "$OUT/gpu_${tag}.csv" &
    SMI=$!
    opts=(--ex "$EX" --ey "$EX" --ez "$EX" --timemax 1.5 --no-seismos --quiet
          --metrics-file "$OUT/metrics.csv")
    if [[ $mode == avec ]]; then
      rm -rf "${TMP:?}/snaps" && mkdir -p "$TMP/snaps"
      opts+=(--snapshots --snap-interval 50 --snap-folder "$TMP/snaps")
    fi
    "$EXE" "${opts[@]}" > "$OUT/log_${tag}.txt"
    kill "$SMI"; wait "$SMI" 2>/dev/null || true
    echo "$tag" >> "$OUT/ordre.txt"
    echo "fini : $tag"
  done
done
rm -rf "${TMP:?}"
echo "Resultats dans $OUT ; resume : python3 analysis/anomalie_calcul.py $OUT"
