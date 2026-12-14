"""Surcout des images in situ, mesure contre une execution sans image
(meme binaire, meme campagne : benchmark/bench_images.sh).

Pour chaque taille (S, M, L) et chaque configuration (host_p6, device_p6, device_p3) :
  surcout = mediane(temps total avec images) - mediane(temps total sans image)
  intervalle = [min(avec) - max(sans) ; max(avec) - min(sans)]   (pire ecart possible)
Les chronometres de phases servent a decomposer ce surcout, pas a le remplacer.

Usage (depuis la racine du depot) :
    python3 analysis/surcout_images.py benchmark/results/<dossier_de_la_campagne>
"""
import csv
import statistics
import sys

DOSSIER = sys.argv[1]
TAILLES = ["S", "M", "L"]
PHASES_IMAGES = ["image_init_s", "image_extract_s", "image_copy_s", "image_write_s", "image_fsync_s"]
PHASES_SLICES = ["slice_init_s", "slice_extract_time_s", "slice_write_time_s", "slice_fsync_time_s"]
CONFIGS = {  # configuration -> colonnes de ses phases dans metrics.csv
    "slices": PHASES_SLICES,
    "host_p6": PHASES_IMAGES,
    "device_p6": PHASES_IMAGES,
    "device_p3": PHASES_IMAGES,
}
REPS = range(1, 6)  # rep0 = chauffe, ecartee


def lire(taille, config, colonne):
    """Valeurs d'une colonne de metrics.csv sur les 5 repetitions mesurees."""
    valeurs = []
    for rep in REPS:
        with open(f"{DOSSIER}/{taille}/{config}/rep{rep}/metrics.csv") as f:
            valeurs.append(float(next(csv.DictReader(f))[colonne]))
    return valeurs


lignes = []
for taille in TAILLES:
    sans = lire(taille, "sans", "total_time_s")
    ref = statistics.median(sans)
    for config in CONFIGS:
        avec = lire(taille, config, "total_time_s")
        surcout = statistics.median(avec) - ref
        bas, haut = min(avec) - max(sans), max(avec) - min(sans)
        phases = sum(statistics.median(lire(taille, config, p)) for p in CONFIGS[config])
        lignes.append({
            "taille": taille,
            "config": config,
            "total_sans_s": round(ref, 3),
            "total_avec_s": round(statistics.median(avec), 3),
            "surcout_s": round(surcout, 3),
            "surcout_min_s": round(bas, 3),
            "surcout_max_s": round(haut, 3),
            "surcout_pct": round(100 * surcout / ref, 2),
            "somme_phases_s": round(phases, 3),
        })

sortie = f"{DOSSIER}/surcout_images.csv"
with open(sortie, "w", newline="") as f:
    w = csv.DictWriter(f, fieldnames=lignes[0].keys())
    w.writeheader()
    w.writerows(lignes)

print(f"{'taille':6} {'config':10} {'sans (s)':>9} {'avec (s)':>9} {'surcout (s) [min ; max]':>26} {'%':>7} {'phases (s)':>10}")
for l in lignes:
    print(f"{l['taille']:6} {l['config']:10} {l['total_sans_s']:9.3f} {l['total_avec_s']:9.3f} "
          f"{l['surcout_s']:8.3f} [{l['surcout_min_s']:.3f} ; {l['surcout_max_s']:.3f}] "
          f"{l['surcout_pct']:7.2f} {l['somme_phases_s']:10.3f}")
print("Tableau enregistre :", sortie)