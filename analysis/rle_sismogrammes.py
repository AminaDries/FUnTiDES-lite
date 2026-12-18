#!/usr/bin/env python3
"""Quantification et RLE appliques aux sismogrammes (meme codage que les snapshots).

Pour chaque recepteur, la trace est quantifiee sur 8 ou 16 bits avec ses propres bornes,
puis codee en RLE. Le script ecrit les octets et les taux dans un CSV.

Usage :
  python3 analysis/rle_sismogrammes.py benchmark/results/tp3_sorties_pilotees/200/ref/run1/seismos.csv
"""
import argparse
import csv

import numpy as np

from delta_rle import quantifier
from ordre_noeuds import octets_rle


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("seismos")
    ap.add_argument("--out", default="analysis/resultats_compression/rle_sismogrammes.csv")
    a = ap.parse_args()

    d = np.loadtxt(a.seismos, delimiter=",", skiprows=1)
    traces = d[:, 1:].T.astype(np.float32)
    n = traces.shape[1]

    lignes = []
    print(f"{traces.shape[0]} recepteurs, {n} echantillons")
    print(f"{'bits':>4} {'float32':>9} {'quantifie':>10} {'quantifie+RLE':>14} {'RLE seul':>9} {'total':>7}")
    for nbits in (8, 16):
        larg = nbits // 8
        brut = quant = rle = 0
        for t in traces:
            q = quantifier(t, t.min(), t.max(), nbits)
            brut += 4 * n
            quant += larg * n
            rle += octets_rle(q, larg)
        lignes.append(dict(bits=nbits, octets_float32=brut, octets_quantifie=quant,
                           octets_quantifie_rle=rle, gain_rle=quant / rle,
                           gain_total=brut / rle))
        print(f"{nbits:>4} {brut:>9} {quant:>10} {rle:>14} {quant / rle:>9.2f} {brut / rle:>7.2f}")

    with open(a.out, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(lignes[0].keys()))
        w.writeheader()
        w.writerows(lignes)


if __name__ == "__main__":
    main()
