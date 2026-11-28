"""Effet de la granularite temporelle sur la precision des analyses.

En in-situ, une analyse peut voir la pression a CHAQUE pas. En ad-hoc, elle ne voit
que les pas ecrits (un snapshot tous les k pas). On part de sismogrammes enregistres
a chaque pas (reference exacte) et on les sous-echantillonne tous les k pas, comme le
ferait une analyse ad-hoc sur des snapshots espaces. On mesure l'erreur sur :
  - le maximum de |p|      (le pic peut tomber entre deux sorties)
  - l'energie sum p^2 dt   (integrale estimee avec un pas k fois plus grand)
  - l'instant du pic       (connu seulement a k pas pres)
Le premier pas ecrit depend de l'instant de depart des sorties : on donne l'erreur
pour un depart au pas 0 (comme notre code) et la pire erreur sur tous les departs.

Usage :
  python3 analysis/granularite.py benchmark/results/tp3_seuils/ref/seismos.csv \
      --out benchmark/results/granularite
"""
import argparse
import csv
import os

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

INTERVALLES = [1, 2, 5, 10, 25, 50, 100]


def erreurs(t, p, k, depart):
    dt = t[1] - t[0]
    idx = np.arange(depart, len(t), k)
    q = p[idx]
    vrai_max = np.max(np.abs(p), axis=0)
    vrai_e = np.sum(p ** 2, axis=0) * dt
    vrai_tp = t[np.argmax(np.abs(p), axis=0)]
    e_max = np.abs(np.max(np.abs(q), axis=0) - vrai_max) / vrai_max
    e_e = np.abs(np.sum(q ** 2, axis=0) * dt * k - vrai_e) / vrai_e
    e_tp = np.abs(t[idx][np.argmax(np.abs(q), axis=0)] - vrai_tp)
    return e_max, e_e, e_tp


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("seismos")
    ap.add_argument("--out", default="benchmark/results/granularite")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    s = np.loadtxt(a.seismos, delimiter=",", skiprows=1)
    t, p = s[:, 0], s[:, 1:]
    dt = t[1] - t[0]

    lignes = []
    for k in INTERVALLES:
        e0 = erreurs(t, p, k, 0)
        pires = [erreurs(t, p, k, d) for d in range(k)]
        lignes.append({
            "intervalle_pas": k,
            "intervalle_s": k * dt,
            "err_max_depart0_moy": float(np.mean(e0[0])),
            "err_max_pire": float(max(np.max(x[0]) for x in pires)),
            "err_energie_depart0_moy": float(np.mean(e0[1])),
            "err_energie_pire": float(max(np.max(x[1]) for x in pires)),
            "err_tpic_depart0_moy_s": float(np.mean(e0[2])),
            "err_tpic_pire_s": float(max(np.max(x[2]) for x in pires)),
        })

    with open(os.path.join(a.out, "granularite.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(lignes[0].keys()))
        w.writeheader()
        w.writerows(lignes)
    with open(os.path.join(a.out, "resume_granularite.md"), "w") as f:
        f.write(f"# Granularite temporelle ({p.shape[1]} recepteurs, dt = {dt:g} s)\n\n")
        f.write("Erreur relative sur max|p| et sur l'energie, erreur absolue sur l'instant du "
                "pic ; moyenne sur les recepteurs (depart au pas 0) et pire cas sur tous les "
                "departs possibles.\n\n")
        f.write("| intervalle (pas) | max : moy. | max : pire | energie : moy. | energie : pire "
                "| t_pic : moy. (ms) | t_pic : pire (ms) |\n|---|---|---|---|---|---|---|\n")
        for l in lignes:
            f.write(f"| {l['intervalle_pas']} | {100*l['err_max_depart0_moy']:.2f} % | "
                    f"{100*l['err_max_pire']:.2f} % | {100*l['err_energie_depart0_moy']:.2f} % | "
                    f"{100*l['err_energie_pire']:.2f} % | {1e3*l['err_tpic_depart0_moy_s']:.1f} | "
                    f"{1e3*l['err_tpic_pire_s']:.1f} |\n")
    print(open(os.path.join(a.out, "resume_granularite.md")).read())

    K = [l["intervalle_pas"] for l in lignes]
    fig, ax = plt.subplots(1, 3, figsize=(13, 3.8))
    for axe, cle, titre, ech, unite in (
            (ax[0], "err_max", "Erreur sur le maximum de |p|", 100, "erreur relative (%)"),
            (ax[1], "err_energie", "Erreur sur l'energie", 100, "erreur relative (%)"),
            (ax[2], "err_tpic", "Erreur sur l'instant du pic", 1e3, "erreur (ms)")):
        suf = "_s" if cle == "err_tpic" else ""
        axe.plot(K, [ech * l[f"{cle}_depart0_moy{suf}"] for l in lignes], "o-",
                 color="#00798c", label="depart au pas 0, moyenne des recepteurs")
        axe.plot(K, [ech * l[f"{cle}_pire{suf}"] for l in lignes], "s--",
                 color="#d1495b", label="pire cas (tous departs, tous recepteurs)")
        axe.axvline(50, color="#9aa0a6", lw=1, ls=":")
        if cle == "err_tpic":
            axe.set_yscale("symlog", linthresh=1.0)
        axe.set_xscale("log")
        axe.set_xlabel("intervalle entre deux sorties (pas)")
        axe.set_ylabel(unite)
        axe.set_title(titre)
        axe.grid(alpha=0.3)
        axe.spines[["top", "right"]].set_visible(False)
    ax[0].legend(frameon=False, fontsize=7)
    ax[0].text(52, ax[0].get_ylim()[1] * 0.9, "notre intervalle", fontsize=7, color="#6b7078")
    fig.tight_layout()
    fig.savefig(os.path.join(a.out, "granularite.png"), dpi=150)
    print("Figure :", os.path.join(a.out, "granularite.png"))


if __name__ == "__main__":
    main()
