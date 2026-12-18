# Temps du script de vitesse in situ (TP2 n°2)

Mesure du post-traitement `analysis/vitesse_insitu.py` sur le fichier des pics par nœud
(`insitu_vel.csv`) écrit par semproxy. Un run par taille, le 18/12/2026, commit 2c92b5f,
RTX 5050 Laptop (driver 595.112.07, CUDA 13.5), mode performance, sur secteur.

Simulation : `analysis/bench_adhoc_insitu.py --config S=50 M=100 L=200 --modes insitu --repeats 1 --no-python`
Script : `/usr/bin/time -v python3 analysis/vitesse_insitu.py insitu_vel.csv --interval 50 --dernier 1450`
(fichier encore dans le cache, juste après la simulation)

| Taille | Fichier des pics | Simulation in situ (s) | Script de vitesse (s) | Pic mémoire du script | Vitesse |
|---|---|---|---|---|---|
| S | 32,9 Mo  | 1,62  | 0,40  | 0,17 Go | 1463 m/s |
| M | 259,5 Mo | 12,39 | 2,64  | 1,1 Go  | 1462 m/s |
| L | 2060 Mo  | 98,4  | 21,72 | 8,6 Go  | 1462 m/s |

Les tableaux `tab:snap` et `tab:refbin` du rapport ajoutent ce temps aux médianes de leurs
campagnes respectives.

# Test du récepteur sur la face maximale (TP1 n°7)

`semproxy --ex 50 --ey 50 --ez 50 --timemax 1.5 --receivers-file rec_bord.csv`, récepteurs
(2000,1000,1000) et (2000,2000,2000) : pas d'erreur, max|p| = 0,0788 et 0,183, aucun nan.
