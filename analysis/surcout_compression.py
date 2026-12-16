"""Tableau de surcout de la compression, calcule depuis resultats.csv.

Usage : python3 analysis/surcout_compression.py benchmark/results/compression_gpu_XXXX
Le surcout est le temps total du processus (wall_s), par rapport au mode "sans"
de la meme campagne. On donne la mediane et [min ; max] des runs.
"""
import csv
import statistics as st
import sys
from pathlib import Path

dossier = Path(sys.argv[1])
lignes = list(csv.DictReader(open(dossier / "resultats.csv", encoding="utf-8")))

tailles = ["S", "M", "L"]
modes = ["sans", "bin", "f16", "q8", "q8_rle", "q16_rle", "q8_rle_host"]


def valeurs(taille, mode, colonne):
    return [float(l[colonne]) for l in lignes
            if l["taille"] == taille and l["mode"] == mode]


sortie = []
for t in tailles:
    ref = valeurs(t, "sans", "wall_s")
    ref_med = st.median(ref) if ref else None
    for m in modes:
        w = valeurs(t, m, "wall_s")
        if not w:
            continue
        med = st.median(w)
        octets = st.median(valeurs(t, m, "octets_snapshots"))
        surcout = (med / ref_med - 1) * 100 if ref_med and m != "sans" else None
        sortie.append([t, m, len(w), med, min(w), max(w), octets, surcout])

with open(dossier / "surcouts.csv", "w", newline="", encoding="utf-8") as f:
    e = csv.writer(f)
    e.writerow(["taille", "mode", "runs", "wall_med_s", "wall_min_s",
                "wall_max_s", "octets", "surcout_pct"])
    for l in sortie:
        e.writerow([l[0], l[1], l[2], f"{l[3]:.3f}", f"{l[4]:.3f}",
                    f"{l[5]:.3f}", int(l[6]),
                    "" if l[7] is None else f"{l[7]:.1f}"])

print(f"{'taille':6} {'mode':12} {'runs':4} {'med (s)':>9} {'[min ; max]':>20} "
      f"{'octets':>14} {'surcout':>9}")
for t, m, n, med, mn, mx, o, s in sortie:
    sc = "-" if s is None else f"{s:+.1f} %"
    print(f"{t:6} {m:12} {n:4} {med:9.3f} {f'[{mn:.3f} ; {mx:.3f}]':>20} "
          f"{int(o):14} {sc:>9}")
print(f"\nEcrit : {dossier / 'surcouts.csv'}")
