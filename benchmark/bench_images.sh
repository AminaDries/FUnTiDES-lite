#!/bin/bash
# TP3 partie 1 et TP2 slices : images (host/device) et slices CSV,
# contre une reference sans sortie (meme binaire, meme campagne) pour le surcout.
# A lancer depuis la racine du depot, sur la machine GPU.
set -e
BIN=${BIN:-./build-cuda/bin/semproxy}   # binaire compile avec CUDA
OUT=${OUT:-results_images}               # dossier des resultats
REPS=6                                   # 1 chauffe + 5 mesures
FSYNC=${FSYNC:-}                         # NOUVEAU : vide = sans fsync (meme protocole que la compression) ; FSYNC=--fsync pour l'activer

# informations demandees par l'annexe (section 8)
mkdir -p "$OUT"
git rev-parse --short HEAD > "$OUT/commit.txt"
git status --porcelain --untracked-files=no > "$OUT/modifs_non_commitees.txt"
nvidia-smi > "$OUT/gpu.txt" 2>&1 || true
df -T "$OUT" > "$OUT/filesystem.txt"
echo "fsync: ${FSYNC:-non}" > "$OUT/protocole.txt"   # NOUVEAU : protocole ecrit avec les resultats

for size in S:50 M:100 L:200; do
  name=${size%%:*}; n=${size##*:}
  for cfg in sans:- slices:- host:p6 device:p6 device:p3; do   # "sans" = reference, "slices" = slices CSV (TP2)    
    mode=${cfg%%:*}; fmt=${cfg##*:}
    for rep in $(seq 0 $((REPS-1))); do
      if [ "$mode" = sans ]; then
        dir="$OUT/$name/sans/rep$rep"
        IMG=""                                        # reference sans sortie
      elif [ "$mode" = slices ]; then
        dir="$OUT/$name/slices/rep$rep"
        IMG="--slices --slice-pos 1000 --slice-folder $dir/slices"   # slices CSV (TP2)
      else
        dir="$OUT/$name/${mode}_${fmt}/rep$rep"
        IMG="--slice-image --image-mode $mode --image-format $fmt --image-norm local --image-folder $dir/images"
      fi
      mkdir -p "$dir"
      echo ">>> $name  $mode  $fmt  run $rep"
      "$BIN" --ex $n --ey $n --ez $n --timemax 1.5 --snap-interval 50 \
        $IMG $FSYNC \
        --no-seismos --quiet --metrics-file "$dir/metrics.csv" > "$dir/log.txt" 2>&1
      # on ne garde les images que pour rep1 (exemples) ; les autres sont supprimees
      if [ "$rep" != 1 ]; then rm -rf "$dir/images"; fi
      # les slices CSV ne sont pas gardees (111 Mo par run en L) : seuls les temps comptent ici
      rm -rf "$dir/slices"
    done
  done
done
echo "Fini. Resultats dans $OUT"