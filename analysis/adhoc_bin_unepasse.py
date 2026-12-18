"""Workflow ad-hoc optimise : relit des snapshots binaires (float32) une seule fois.

Reference ad-hoc demandee par le retour du TP1 (point 2) : au lieu de trois scripts
qui relisent chacun tous les snapshots CSV, ce script lit chaque snapshot binaire
UNE fois et fait les trois analyses pendant cette lecture :
  - statistiques (min, max, moyenne, variance, max|p|, energie), comme stats_adhoc.py ;
  - histogramme a bornes fixes, comme histogramme_adhoc.py ;
  - pic de |p| par noeud, puis vitesse du front avec la MEME regression que
    vitesse_insitu.py (t_pic moyen par couche de 25 m, r < rmax).

Le temps de lecture (read_s) et le temps d'analyse (analysis_s) sont mesures a part,
avec une horloge monotone, et ecrits dans un petit JSON lu par bench_adhoc_insitu.py.

Format des fichiers (field_codec.h) : en-tete de 32 octets, puis les valeurs float32.
  coords.bin           : 3 x N valeurs (x, y, z de chaque noeud)
  snapshot_XXXXXX.bin  : N valeurs (pression)

Usage :
  python3 analysis/adhoc_bin_unepasse.py DOSSIER_SNAPSHOTS --borne 2.23736 --bins 51 \
      --out-dir DOSSIER_RESULTATS
"""
import argparse
import csv
import glob
import json
import os
import re
import time

import numpy as np

ENTETE = 32  # octets (magic, version, nb_values, timestep, codec, nbits, vmin, vmax)


def lire_bin(chemin):
    """Valeurs float32 d'un fichier binaire du solveur (sans RLE)."""
    with open(chemin, "rb") as f:
        entete = f.read(ENTETE)
        nb = int(np.frombuffer(entete, dtype=np.uint32, count=1, offset=8)[0])
        codec = int(np.frombuffer(entete, dtype=np.uint32, count=1, offset=16)[0])
        if codec != 0:
            raise SystemExit(f"{chemin} : format compresse (codec {codec}), "
                             "lancer le solveur avec --snap-format bin sans --snap-rle")
        return np.fromfile(f, dtype=np.float32, count=nb)


def lister(dossier):
    snaps = []
    for c in glob.glob(os.path.join(dossier, "snapshot_*.bin")):
        m = re.search(r"snapshot_(\d+)\.bin$", c)
        if m:
            snaps.append((int(m.group(1)), c))
    return sorted(snaps)


def vitesse(xyz, pas_pic, i_pic, nb_snap, dt, rmin, rmax_max):
    """Meme regression que vitesse_insitu.py : t_pic = t0 + r / v, par couches."""
    src = (xyz.min(axis=0) + xyz.max(axis=0)) / 2
    r = np.linalg.norm(xyz - src, axis=1)
    t_pic = pas_pic * dt
    rmax = r.max()
    for lo in np.arange(0.0, r.max() + 50.0, 50.0):
        m = (r >= lo) & (r < lo + 50.0)
        if m.sum() and np.mean(i_pic[m] == nb_snap - 1) > 0.10:
            rmax = lo  # au-dela, l'onde n'est pas encore passee
            break
    rmax = min(rmax, rmax_max)
    garde = (r >= rmin) & (r < rmax) & (i_pic > 0) & (i_pic < nb_snap - 1)
    rc, tc = [], []
    for lo in np.arange(rmin, rmax, 25.0):
        m = garde & (r >= lo) & (r < lo + 25.0)
        if m.sum():
            rc.append(r[m].mean())
            tc.append(t_pic[m].mean())
    pente, t0 = np.polyfit(rc, tc, 1)
    return 1.0 / pente, t0, int(garde.sum())


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("dossier", help="dossier des snapshots binaires")
    ap.add_argument("--borne", type=float, required=True, help="bornes de l'histogramme [-b, b]")
    ap.add_argument("--bins", type=int, default=51)
    ap.add_argument("--dt", type=float, default=0.001)
    ap.add_argument("--rmin", type=float, default=150.0)
    ap.add_argument("--rmax", type=float, default=600.0)
    ap.add_argument("--out-dir", required=True)
    args = ap.parse_args()
    os.makedirs(args.out_dir, exist_ok=True)

    t_debut = time.perf_counter()
    read_s = 0.0
    analysis_s = 0.0

    t0 = time.perf_counter()
    xyz = lire_bin(os.path.join(args.dossier, "coords.bin")).reshape(-1, 3)
    read_s += time.perf_counter() - t0

    snaps = lister(args.dossier)
    if not snaps:
        raise SystemExit("aucun snapshot_*.bin dans " + args.dossier)

    stats, histos = [], []
    amp = None
    for k, (pas, chemin) in enumerate(snaps):
        t0 = time.perf_counter()
        p32 = lire_bin(chemin)
        t1 = time.perf_counter()
        p = p32.astype(np.float64)
        a = np.abs(p)
        stats.append({"step": pas, "t": pas * args.dt, "min": p.min(), "max": p.max(),
                      "mean": p.mean(), "var": p.var(), "max_abs": a.max(),
                      "energie": float(np.dot(p, p))})
        comptes, _ = np.histogram(p, bins=args.bins, range=(-args.borne, args.borne))
        histos.append({"step": pas, "hors_bornes": len(p) - int(comptes.sum()),
                       **{f"count_{i}": int(c) for i, c in enumerate(comptes)}})
        if amp is None:
            amp = a.copy()
            i_pic = np.zeros(a.shape[0], dtype=np.int32)
            pas_pic = np.full(a.shape[0], pas, dtype=np.int64)
        else:
            plus = a > amp  # '>' strict : on garde le 1er pic, comme l'in situ
            amp[plus] = a[plus]
            i_pic[plus] = k
            pas_pic[plus] = pas
        t2 = time.perf_counter()
        read_s += t1 - t0
        analysis_s += t2 - t1

    t0 = time.perf_counter()
    v, t_emis, nb_garde = vitesse(xyz, pas_pic, i_pic, len(snaps), args.dt,
                                  args.rmin, args.rmax)
    analysis_s += time.perf_counter() - t0

    t0 = time.perf_counter()
    for nom, lignes in (("stats_bin.csv", stats), ("hist_bin.csv", histos)):
        with open(os.path.join(args.out_dir, nom), "w", newline="") as f:
            w = csv.DictWriter(f, fieldnames=list(lignes[0].keys()))
            w.writeheader()
            w.writerows(lignes)
    ecriture_s = time.perf_counter() - t0

    bilan = {"snapshots": len(snaps), "noeuds": int(xyz.shape[0]),
             "vitesse_m_s": float(v), "t_emission_s": float(t_emis),
             "noeuds_gardes": nb_garde, "read_s": read_s, "analysis_s": analysis_s,
             "write_s": ecriture_s, "total_s": time.perf_counter() - t_debut}
    with open(os.path.join(args.out_dir, "bilan_bin.json"), "w") as f:
        json.dump(bilan, f, indent=2)
    print(f"{len(snaps)} snapshots, {xyz.shape[0]} noeuds : lecture {read_s:.2f} s, "
          f"analyses {analysis_s:.2f} s, vitesse {v:.0f} m/s")


if __name__ == "__main__":
    main()
