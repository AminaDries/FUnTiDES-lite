"""Figure : cout des images in situ, construites sur le CPU ou sur le GPU.

Lit les metrics.csv de la campagne images (rep1 a rep5, rep0 = chauffe ecartee),
calcule la mediane de chaque phase et trace des barres empilees :
une colonne par taille (S, M, L), deux barres par taille (CPU, GPU).

Usage (depuis la racine du depot) :
    python3 analysis/figure_cout_images.py
"""
import csv
import statistics

import matplotlib
matplotlib.use("Agg")  # pas d'ecran : on enregistre directement le PNG
import matplotlib.pyplot as plt

DOSSIER = "benchmark/results/images_gpu_20261109_0924"
TAILLES = ["S", "M", "L"]
MODES = {"host_p6": "CPU", "device_p6": "GPU"}
PHASES = {  # colonne de metrics.csv -> legende
    "image_init_s": "table pixel → nœud (une fois)",
    "image_extract_s": "construction de l'image",
    "image_copy_s": "copie GPU → hôte",
    "image_write_s": "écriture",
    "image_fsync_s": "fsync",
}
SORTIE = f"{DOSSIER}/cout_images.png"


def mediane_ms(taille, mode, colonne):
    """Mediane sur les 5 repetitions d'une colonne, en millisecondes."""
    valeurs = []
    for rep in range(1, 6):
        with open(f"{DOSSIER}/{taille}/{mode}/rep{rep}/metrics.csv") as f:
            ligne = next(csv.DictReader(f))
        valeurs.append(float(ligne[colonne]) * 1000)
    return statistics.median(valeurs)


fig, axes = plt.subplots(1, len(TAILLES), figsize=(12, 4.5))
for ax, taille in zip(axes, TAILLES):
    bas = [0.0] * len(MODES)
    for colonne, legende in PHASES.items():
        hauteurs = [mediane_ms(taille, mode, colonne) for mode in MODES]
        ax.bar(list(MODES.values()), hauteurs, bottom=bas, label=legende)
        bas = [b + h for b, h in zip(bas, hauteurs)]
    calcul = mediane_ms(taille, "device_p6", "compute_time_s") / 1000
    ax.set_title(f"{taille} (calcul : {calcul:.1f} s)")
    ax.set_ylabel("temps cumulé sur 30 images (ms)")
    ax.grid(axis="y", alpha=0.3)

poignees, noms = axes[0].get_legend_handles_labels()
fig.legend(poignees, noms, loc="lower center", ncol=len(PHASES), fontsize=9)
fig.suptitle("Coût des images in situ (P6), médiane de 5 répétitions, machine GPU")
fig.tight_layout(rect=(0, 0.08, 1, 1))  # laisse de la place en bas pour la legende
fig.savefig(SORTIE, dpi=150)
print("Figure enregistrée :", SORTIE)