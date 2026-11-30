"""Figure : la meme simulation (M) avec les trois normalisations d'image.

Lit les images PPM (P6) produites par la simulation (option --slice-image)
et les affiche en grille : une ligne par normalisation, une colonne par instant.

Usage (depuis la racine du depot) :
    python3 analysis/figure_normalisations.py
"""
import os

import matplotlib
matplotlib.use("Agg")  # pas d'ecran : on enregistre directement le PNG
import matplotlib.pyplot as plt
import numpy as np

RES = "benchmark/results"
DOSSIERS = {
    "local": f"{RES}/images_gpu_20261109_0924/M/device_p6/rep1/images",
    "running": f"{RES}/images_norm/M_running",
    "fixed (B = 2,6)": f"{RES}/images_norm/M_fixed",
}
PAS = [100, 200, 300, 500, 800, 1400]  # pas de temps affiches
DT = 0.001                             # pas de temps (s)
SORTIE = "benchmark/results/images_norm/comparaison_normalisations_M.png"


def lire_p6(chemin):
    """Lit une image PPM binaire (P6) et renvoie un tableau (hauteur, largeur, 3)."""
    with open(chemin, "rb") as f:
        assert f.readline().strip() == b"P6", "format attendu : P6"
        largeur, hauteur = map(int, f.readline().split())
        f.readline()  # valeur max (255)
        pixels = np.frombuffer(f.read(), dtype=np.uint8)
    return pixels.reshape(hauteur, largeur, 3)


fig, axes = plt.subplots(len(DOSSIERS), len(PAS), figsize=(2.4 * len(PAS), 2.5 * len(DOSSIERS)))
for i, (nom, dossier) in enumerate(DOSSIERS.items()):
    for j, pas in enumerate(PAS):
        ax = axes[i, j]
        ax.imshow(lire_p6(os.path.join(dossier, f"slice_{pas:06d}.ppm")))
        ax.set_xticks([])
        ax.set_yticks([])
        if i == 0:
            ax.set_title(f"pas {pas} (t = {pas * DT:g} s)", fontsize=9)
        if j == 0:
            ax.set_ylabel(nom, fontsize=10)

fig.suptitle("Même simulation (M, plan z = 1000 m, coolwarm), trois normalisations")
fig.tight_layout()
fig.savefig(SORTIE, dpi=150)
print("Figure enregistrée :", SORTIE)