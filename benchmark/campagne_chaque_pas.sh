#!/usr/bin/env bash
# Analyse in situ a CHAQUE pas contre une analyse limitee aux pas sauvegardes
# (retour du prof : montrer ce que l'ad-hoc manque entre deux snapshots, et a quel cout).
#
# Pour S, M et L, trois configurations, meme binaire, meme campagne :
#   sans : aucune sortie (reference de temps)
#   k50  : statistiques du champ et pic par noeud tous les 50 pas (= instants des snapshots)
#   k1   : les memes analyses a chaque pas
# 1 chauffe + 5 runs par configuration. Les fichiers d'analyse du run 1 sont gardes pour
# analysis/analyse_chaque_pas.py ; le gros fichier des pics par noeud est supprime ensuite.
#
# Usage : bash benchmark/campagne_chaque_pas.sh [executable]
set -euo pipefail

EXE=${1:-build-release/bin/semproxy}
OUT=benchmark/results/chaque_pas_$(date +%Y%m%d_%H%M)
REPS=${REPS:-5}
TAILLES=${TAILLES:-"S:50 M:100 L:200"}   # pour un test rapide : TAILLES="S:10 M:12" REPS=2
mkdir -p "$OUT"
{
  echo "date : $(date '+%Y-%m-%d %H:%M')"
  echo "commit : $(git rev-parse HEAD) ($(git rev-parse --abbrev-ref HEAD))"
  echo "modifications non commitees : $(git status --porcelain --untracked-files=no | wc -l) fichier(s)"
  nvidia-smi --query-gpu=name,memory.total,driver_version --format=csv,noheader | sed 's/^/GPU : /'
} | tee "$OUT/machine.txt"

lancer() {  # taille n config run
  local nom=$1 n=$2 cfg=$3 run=$4
  local d="$OUT/$nom/$cfg/run$run"
  mkdir -p "$d"
  local opts=(--ex "$n" --ey "$n" --ez "$n" --timemax 1.5 --no-seismos --quiet
              --metrics-file "$d/metrics.csv")
  case $cfg in
    k50) opts+=(--insitu-stats --insitu-vel --insitu-interval 50
                --insitu-file "$d/insitu_stats.csv" --insitu-vel-file "$d/insitu_vel.csv") ;;
    k1)  opts+=(--insitu-stats --insitu-vel --insitu-interval 1
                --insitu-file "$d/insitu_stats.csv" --insitu-vel-file "$d/insitu_vel.csv") ;;
  esac
  local debut fin
  debut=$(date +%s.%N)
  "$EXE" "${opts[@]}" > "$d/log.txt"
  fin=$(date +%s.%N)
  echo "$nom,$cfg,$run,$(echo "$fin - $debut" | bc)" >> "$OUT/wall.csv"
  # on ne garde les pics par noeud que pour le run 1 (ils sont lus puis supprimes)
  if [[ $run != 1 ]]; then rm -f "$d/insitu_vel.csv"; fi
}

echo "taille,config,run,wall_s" > "$OUT/wall.csv"
for t in $TAILLES; do
  nom=${t%%:*}; n=${t##*:}
  echo "=== $nom ($n^3) : chauffe ==="
  "$EXE" --ex "$n" --ey "$n" --ez "$n" --timemax 1.5 --no-seismos --quiet > /dev/null
  for cfg in sans k50 k1; do
    for run in $(seq 1 $REPS); do
      echo "$nom $cfg run $run/$REPS"
      lancer "$nom" "$n" "$cfg" "$run"
    done
  done
done

python3 analysis/analyse_chaque_pas.py "$OUT"
# les pics par noeud (jusqu'a 2 Go en L) ne sont pas versionnes
find "$OUT" -name insitu_vel.csv -delete
echo "Termine : $OUT"
