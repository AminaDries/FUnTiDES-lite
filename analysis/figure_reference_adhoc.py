"""Figures de la reference ad-hoc (CSV) a partir de la campagne GPU finale.

Lit les runs.csv des dossiers S, M, L (5 runs apres chauffe) et trace :
  - reference_adhoc_temps.png : calcul sans snapshots, puis calcul + ecriture avec snapshots ;
  - reference_adhoc_volume_debit.png : volume des 30 snapshots et debit d'ecriture.

Le temps d'ecriture est snapshot_write_time_s : il contient la sonde de copie GPU->hote
(snapshot_copy_s, environ 0,4 % en L).

Usage :
  python3 analysis/figure_reference_adhoc.py benchmark/results/campagne_gpu_tp2_final
"""
import argparse
import csv
import os
import statistics

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

TAILLES = [("S", 50), ("M", 100), ("L", 200)]
GRIS, ARDOISE, ROUGE, VERT = "#9aa0a6", "#4c566a", "#d1495b", "#00798c"


def runs(dossier, taille, mode):
    with open(os.path.join(dossier, taille, "runs.csv")) as f:
        return [l for l in csv.DictReader(f) if l["mode"] == mode and l["run"] != "0"]


def serie(lignes, cle):
    return [float(l[cle]) for l in lignes]


def barres_erreur(valeurs):
    m = statistics.median(valeurs)
    return m, [[m - min(valeurs)], [max(valeurs) - m]]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dossier")
    d = ap.parse_args().dossier

    donnees = {}
    for t, _ in TAILLES:
        sans, adhoc = runs(d, t, "sans"), runs(d, t, "adhoc")
        debits = [float(l["snapshot_bytes"]) / 1e6 / float(l["snapshot_write_time_s"]) for l in adhoc]
        donnees[t] = {
            "sans": serie(sans, "compute_time_s"),
            "calcul": serie(adhoc, "compute_time_s"),
            "ecriture": serie(adhoc, "snapshot_write_time_s"),
            "volume_go": [v / 1e9 for v in serie(adhoc, "snapshot_bytes")],
            "debit": debits,
        }

    fig, ax = plt.subplots(figsize=(7.5, 4))
    larg = 0.34
    for i, (t, e) in enumerate(TAILLES):
        s = donnees[t]
        m_sans, err_sans = barres_erreur(s["sans"])
        m_calc, _ = barres_erreur(s["calcul"])
        m_ecr, err_ecr = barres_erreur(s["ecriture"])
        ax.bar(i - larg / 2, m_sans, larg * 0.92, color=GRIS, yerr=err_sans, capsize=2,
               label="calcul, sans snapshots" if i == 0 else None)
        ax.bar(i + larg / 2, m_calc, larg * 0.92, color=ARDOISE,
               label="calcul, avec snapshots" if i == 0 else None)
        ax.bar(i + larg / 2, m_ecr, larg * 0.92, bottom=m_calc, color=ROUGE,
               yerr=err_ecr, capsize=2, label="écriture des snapshots" if i == 0 else None)
        ax.text(i - larg / 2, m_sans * 1.15, f"{m_sans:.1f} s", ha="center", fontsize=8)
        ax.text(i + larg / 2, (m_calc + m_ecr) * 1.15, f"{m_calc + m_ecr:.0f} s",
                ha="center", fontsize=8)
    ax.set_yscale("log")
    ax.set_ylim(0.3, 4000)
    ax.set_xticks(range(3), [f"{t} ({e}³)" for t, e in TAILLES])
    ax.set_xlabel("maillage (éléments)")
    ax.set_ylabel("temps (s, échelle logarithmique)")
    ax.spines[["top", "right"]].set_visible(False)
    ax.grid(axis="y", alpha=0.3)
    ax.legend(frameon=False, fontsize=8, loc="upper left")
    fig.tight_layout()
    fig.savefig(os.path.join(d, "reference_adhoc_temps.png"), dpi=150)

    fig, (a1, a2) = plt.subplots(1, 2, figsize=(8, 3.6))
    for i, (t, e) in enumerate(TAILLES):
        s = donnees[t]
        v = statistics.median(s["volume_go"])
        a1.bar(i, v, 0.55, color=VERT)
        a1.text(i, v + 1.0, f"{v:.1f} Go" if v >= 1 else f"{v * 1000:.0f} Mo",
                ha="center", fontsize=8)
        m, err = barres_erreur(s["debit"])
        a2.bar(i, m, 0.55, color=ROUGE, yerr=err, capsize=2)
        a2.text(i, m * 1.03 + 1, f"{m:.0f} Mo/s", ha="center", fontsize=8)
    for ax, titre, ylab in ((a1, "Volume écrit (30 snapshots)", "volume (Go)"),
                            (a2, "Débit d'écriture", "débit (Mo/s)")):
        ax.set_xticks(range(3), [f"{t} ({e}³)" for t, e in TAILLES])
        ax.set_xlabel("maillage (éléments)")
        ax.set_ylabel(ylab)
        ax.set_title(titre, fontsize=10)
        ax.spines[["top", "right"]].set_visible(False)
        ax.grid(axis="y", alpha=0.3)
    a1.set_ylim(0, 48)
    a2.set_ylim(0, 60)
    fig.tight_layout()
    fig.savefig(os.path.join(d, "reference_adhoc_volume_debit.png"), dpi=150)

    for t, _ in TAILLES:
        s = donnees[t]
        print(t, "sans %.2f" % statistics.median(s["sans"]),
              "calcul %.2f" % statistics.median(s["calcul"]),
              "ecriture %.1f [%.1f ; %.1f]" % (statistics.median(s["ecriture"]),
                                              min(s["ecriture"]), max(s["ecriture"])),
              "volume %.2f Go" % statistics.median(s["volume_go"]),
              "debit %.1f [%.1f ; %.1f] Mo/s" % (statistics.median(s["debit"]),
                                               min(s["debit"]), max(s["debit"])))


if __name__ == "__main__":
    main()
