"""Resume de benchmark/anomalie_calcul.sh : temps de calcul et etat du GPU.

Pour chaque run : temps de calcul (metrics.csv), et, pendant que le GPU calcule
(utilisation > 50 %), la frequence SM, la temperature et la puissance medianes.
Si l'hypothese est juste, les runs "avec" snapshots ont une frequence plus haute et
une temperature plus basse pendant le calcul que les runs "sans".

Usage : python3 analysis/anomalie_calcul.py benchmark/results/anomalie_calcul_XXXX
"""
import csv
import os
import statistics
import sys


def main():
    d = sys.argv[1]
    ordre = [l.strip() for l in open(os.path.join(d, "ordre.txt")) if l.strip()]
    metrics = list(csv.DictReader(open(os.path.join(d, "metrics.csv"))))
    if len(metrics) != len(ordre):
        sys.exit(f"{len(metrics)} lignes de metrics pour {len(ordre)} runs")
    lignes = []
    for tag, m in zip(ordre, metrics):
        sm, temp, puiss = [], [], []
        for r in csv.reader(open(os.path.join(d, f"gpu_{tag}.csv"))):
            try:
                if float(r[5]) > 50:  # le GPU calcule
                    sm.append(float(r[1]))
                    temp.append(float(r[3]))
                    puiss.append(float(r[4]))
            except (ValueError, IndexError):
                continue
        lignes.append({
            "run": tag, "mode": tag.split("_")[0],
            "calcul_s": float(m["compute_time_s"]),
            "freq_sm_mhz": statistics.median(sm) if sm else None,
            "temp_c": statistics.median(temp) if temp else None,
            "puissance_w": statistics.median(puiss) if puiss else None,
            "temp_max_c": max(temp) if temp else None,
        })
    with open(os.path.join(d, "resume.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(lignes[0].keys()))
        w.writeheader()
        w.writerows(lignes)
    print(f"{'run':<12}{'calcul (s)':>11}{'f SM (MHz)':>12}{'T (C)':>8}{'Tmax':>7}{'P (W)':>8}")
    for l in lignes:
        print(f"{l['run']:<12}{l['calcul_s']:>11.2f}{l['freq_sm_mhz'] or 0:>12.0f}"
              f"{l['temp_c'] or 0:>8.0f}{l['temp_max_c'] or 0:>7.0f}{l['puissance_w'] or 0:>8.1f}")
    for mode in ("sans", "avec"):
        g = [l for l in lignes if l["mode"] == mode]
        print(f"{mode} : calcul median {statistics.median(l['calcul_s'] for l in g):.2f} s, "
              f"frequence SM mediane {statistics.median(l['freq_sm_mhz'] for l in g):.0f} MHz")


if __name__ == "__main__":
    main()
