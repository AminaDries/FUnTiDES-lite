"""Ce que l'ad-hoc manque entre deux snapshots, et ce que coute l'in situ a chaque pas.

Lit le dossier de benchmark/campagne_chaque_pas.sh (S, M, L ; configurations sans, k50, k1).

Precision (run 1) :
  - maximum de |p| sur tout le champ et toute la simulation : vu a chaque pas (k1) contre
    vu seulement aux pas sauvegardes (un pas sur 50, comme les snapshots ad-hoc) ;
  - energie du champ : maximum et integrale dans le temps, a chaque pas contre un pas sur 50 ;
  - pic de |p| par noeud : k50 contre k1 (sous-estimation par noeud) et vitesse du front
    deduite des instants de pic.
Cout (5 runs) : temps total et temps des analyses, k1 contre k50 contre sans.

Ecrit chaque_pas.csv, chaque_pas.md et chaque_pas_M.png dans le dossier.
Usage : python3 analysis/analyse_chaque_pas.py benchmark/results/chaque_pas_XXXX
"""
import csv
import os
import statistics as st
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from adhoc_bin_unepasse import vitesse  # meme regression que l'ad-hoc et l'in situ

DT = 0.001
K = 50  # intervalle des snapshots ad-hoc


def stats_csv(chemin):
    with open(chemin) as f:
        lignes = list(csv.DictReader(f))
    step = np.array([int(l["step"]) for l in lignes])
    maxabs = np.array([float(l["max_abs"]) for l in lignes])
    energie = np.array([float(l["energie"]) for l in lignes])
    return step, maxabs, energie


def pics_csv(chemin):
    """x, y, z, max_abs, step_pic du fichier des pics (pandas si present, sinon numpy)."""
    try:
        import pandas as pd
        d = pd.read_csv(chemin, usecols=["x", "y", "z", "max_abs", "step_pic"],
                        dtype={"x": "float32", "y": "float32", "z": "float32",
                               "max_abs": "float64", "step_pic": "int64"})
        return (d[["x", "y", "z"]].to_numpy(), d["max_abs"].to_numpy(),
                d["step_pic"].to_numpy())
    except Exception:  # pandas absent ou incompatible avec numpy
        a = np.loadtxt(chemin, delimiter=",", skiprows=1, usecols=(0, 1, 2, 3, 4))
        return a[:, :3], a[:, 3], a[:, 4].astype(np.int64)


def metrics(chemin):
    with open(chemin) as f:
        return list(csv.DictReader(f))[-1]


def mediane(valeurs):
    return st.median(valeurs), min(valeurs), max(valeurs)


def main():
    d = sys.argv[1]
    wall = {}
    with open(os.path.join(d, "wall.csv")) as f:
        for l in csv.DictReader(f):
            wall.setdefault((l["taille"], l["config"]), []).append(float(l["wall_s"]))

    lignes = []
    for t in ("S", "M", "L"):
        if not os.path.isdir(os.path.join(d, t)):
            continue
        r1 = os.path.join(d, t, "k1", "run1")
        r50 = os.path.join(d, t, "k50", "run1")
        step, maxabs, energie = stats_csv(os.path.join(r1, "insitu_stats.csv"))
        vus = step % K == 0  # les pas qu'un ad-hoc tous les 50 pas aurait sauvegardes
        max_k1, max_k50 = maxabs.max(), maxabs[vus].max()
        e_max_k1, e_max_k50 = energie.max(), energie[vus].max()
        integ = np.trapezoid if hasattr(np, "trapezoid") else np.trapz
        e_int_k1 = integ(energie, step * DT)
        e_int_k50 = integ(energie[vus], step[vus] * DT)

        # pics par noeud : k50 contre k1
        xyz, a1, s1 = pics_csv(os.path.join(r1, "insitu_vel.csv"))
        _, a50, s50 = pics_csv(os.path.join(r50, "insitu_vel.csv"))
        actifs = a1 > 1e-3 * a1.max()  # noeuds que l'onde a vraiment atteints
        sous = 1 - a50[actifs] / a1[actifs]
        n1 = int(step.max()) + 1
        v1, _, _ = vitesse(xyz.astype(np.float64), s1, s1, n1, DT, 150.0, 600.0)
        n50 = (n1 - 1) // K + 1  # analyses aux pas 0, 50, ..., soit 30 pour 1499 pas
        v50, _, _ = vitesse(xyz.astype(np.float64), s50, s50 // K, n50, DT, 150.0, 600.0)

        # couts
        m = {c: [metrics(os.path.join(d, t, c, r, "metrics.csv"))
                 for r in sorted(os.listdir(os.path.join(d, t, c)))] for c in ("sans", "k50", "k1")}
        analyse = {c: [float(x["insitu_stats_s"]) + float(x["insitu_vel_s"]) for x in m[c]]
                   for c in ("k50", "k1")}
        tot = {c: wall[(t, c)] for c in ("sans", "k50", "k1")}
        tsans = st.median(tot["sans"])
        lignes.append({
            "taille": t,
            "max_champ_k1": max_k1, "max_champ_k50": max_k50,
            "err_max_champ_pct": 100 * (1 - max_k50 / max_k1),
            "err_energie_max_pct": 100 * (1 - e_max_k50 / e_max_k1),
            "err_energie_integrale_pct": 100 * (e_int_k50 / e_int_k1 - 1),
            "pic_noeud_sous_moy_pct": 100 * float(sous.mean()),
            "pic_noeud_sous_med_pct": 100 * float(np.median(sous)),
            "noeuds_sous_10pct": 100 * float((sous > 0.10).mean()),
            "vitesse_k1": v1, "vitesse_k50": v50,
            "total_sans_s": tsans, "total_k50_s": st.median(tot["k50"]),
            "total_k1_s": st.median(tot["k1"]),
            "total_k1_min_s": min(tot["k1"]), "total_k1_max_s": max(tot["k1"]),
            "analyses_k50_s": st.median(analyse["k50"]), "analyses_k1_s": st.median(analyse["k1"]),
            "surcout_k1_vs_k50_pct": 100 * (st.median(tot["k1"]) / st.median(tot["k50"]) - 1),
            "surcout_analyses_k1_pct_calcul": 100 * st.median(analyse["k1"])
                / st.median([float(x["compute_time_s"]) for x in m["sans"]]),
        })

        if t == "M":  # figure : ce que l'ad-hoc voit, et ce qu'il manque
            import matplotlib
            matplotlib.use("Agg")
            import matplotlib.pyplot as plt
            fig, ax = plt.subplots(1, 2, figsize=(11, 3.6))
            for a, y, nom in ((ax[0], maxabs, "max |p| du champ"), (ax[1], energie, "énergie du champ")):
                a.plot(step * DT, y, color="#1f4e79", lw=1.2, label="in situ, chaque pas")
                a.plot(step[vus] * DT, y[vus], "o", color="#c0392b", ms=4,
                       label="ad-hoc, un pas sur 50")
                a.set_xlabel("temps (s)")
                a.set_ylabel(nom)
                a.grid(alpha=0.3)
            ax[0].legend(frameon=False)
            fig.tight_layout()
            fig.savefig(os.path.join(d, "chaque_pas_M.png"), dpi=150)

    with open(os.path.join(d, "chaque_pas.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(lignes[0].keys()))
        w.writeheader()
        w.writerows(lignes)
    with open(os.path.join(d, "chaque_pas.md"), "w") as f:
        f.write("| taille | err. max champ | err. énergie max | err. énergie intégrée | "
                "pic par nœud (moy.) | nœuds > 10 % | vitesse k1 / k50 (m/s) | "
                "total sans / k50 / k1 (s) | analyses k50 / k1 (s) |\n|---|---|---|---|---|---|---|---|---|\n")
        for l in lignes:
            f.write(f"| {l['taille']} | {l['err_max_champ_pct']:.2f} % | {l['err_energie_max_pct']:.2f} % | "
                    f"{l['err_energie_integrale_pct']:+.2f} % | {l['pic_noeud_sous_moy_pct']:.1f} % | "
                    f"{l['noeuds_sous_10pct']:.1f} % | {l['vitesse_k1']:.0f} / {l['vitesse_k50']:.0f} | "
                    f"{l['total_sans_s']:.2f} / {l['total_k50_s']:.2f} / {l['total_k1_s']:.2f} | "
                    f"{l['analyses_k50_s']:.3f} / {l['analyses_k1_s']:.3f} |\n")
    print(open(os.path.join(d, "chaque_pas.md")).read())


if __name__ == "__main__":
    main()
