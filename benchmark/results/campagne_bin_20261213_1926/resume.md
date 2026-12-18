# Resume des mesures

- machine : benachour-souhila-LOQ-15IRX10 (inconnu, 20 threads logiques, OMP_NUM_THREADS=20)
- GPU : NVIDIA GeForce RTX 5050 Laptop GPU, 8151 MiB, 595.112.07
- systeme de fichiers : `/dev/mapper/ubuntu--vg-ubuntu--lv ext4   980211368 284518732  645826908  31% /`
- commit : `4f48335642b611dfea99da2a8a3ccc8d580d59b0` (modifications non commitees : False)
- repetitions : 5 ; mediane [min ; max]

## S (50^3 elements)

| mode | runs | total (s) | calcul (s) | ecriture snapshots (s) | dont fsync (s) | in-situ stats (s) | in-situ hist (s) | in-situ vitesse (s) | ecriture in-situ (s) | copie GPU->hote snapshots (s) | copie GPU->hote in-situ (s) | Python ad-hoc (s) | dont lecture (s) | dont analyses (s) | volume ecrit |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| sans | 5 | 0.820 [0.789 ; 0.907] | 0.546 [0.544 ; 0.582] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | - | - | - | 0.00 Mo |
| adhoc_bin | 5, lectures chaud | 0.933 [0.912 ; 0.941] | 0.567 [0.565 ; 0.568] | 0.110 [0.107 ; 0.112] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.064 [0.064 ; 0.068] | 0.000 [0.000 ; 0.000] | 0.647 [0.642 ; 0.853] | 0.019 [0.019 ; 0.025] | 0.548 [0.546 ; 0.681] | 136.00 Mo |
| insitu | 5 | 1.538 [1.535 ; 1.558] | 0.546 [0.545 ; 0.546] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.011 [0.011 ; 0.011] | 0.007 [0.007 ; 0.007] | 0.002 [0.002 ; 0.002] | 0.721 [0.718 ; 0.726] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | - | - | - | 32.93 Mo |

## M (100^3 elements)

| mode | runs | total (s) | calcul (s) | ecriture snapshots (s) | dont fsync (s) | in-situ stats (s) | in-situ hist (s) | in-situ vitesse (s) | ecriture in-situ (s) | copie GPU->hote snapshots (s) | copie GPU->hote in-situ (s) | Python ad-hoc (s) | dont lecture (s) | dont analyses (s) | volume ecrit |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| sans | 5 | 6.691 [6.682 ; 6.696] | 6.345 [6.331 ; 6.350] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | - | - | - | 0.00 Mo |
| adhoc_bin | 5, lectures chaud | 7.475 [7.415 ; 7.489] | 6.173 [6.125 ; 6.177] | 0.944 [0.936 ; 0.950] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.508 [0.501 ; 0.518] | 0.000 [0.000 ; 0.000] | 4.934 [4.922 ; 4.950] | 0.128 [0.127 ; 0.128] | 4.728 [4.714 ; 4.742] | 1071.92 Mo |
| insitu | 5 | 12.482 [12.467 ; 12.529] | 6.294 [6.289 ; 6.323] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.090 [0.089 ; 0.091] | 0.062 [0.062 ; 0.062] | 0.015 [0.015 ; 0.015] | 5.636 [5.627 ; 5.641] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | - | - | - | 259.52 Mo |

## L (200^3 elements)

| mode | runs | total (s) | calcul (s) | ecriture snapshots (s) | dont fsync (s) | in-situ stats (s) | in-situ hist (s) | in-situ vitesse (s) | ecriture in-situ (s) | copie GPU->hote snapshots (s) | copie GPU->hote in-situ (s) | Python ad-hoc (s) | dont lecture (s) | dont analyses (s) | volume ecrit |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| sans | 5 | 52.166 [52.067 ; 52.259] | 51.090 [50.971 ; 51.194] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | - | - | - | 0.00 Mo |
| adhoc_bin | 5, lectures chaud | 61.212 [60.062 ; 61.431] | 49.709 [49.653 ; 49.864] | 9.121 [9.100 ; 9.165] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 3.958 [3.957 ; 3.976] | 0.000 [0.000 ; 0.000] | 34.389 [34.207 ; 34.417] | 1.163 [1.153 ; 1.191] | 33.115 [32.969 ; 33.171] | 8511.52 Mo |
| insitu | 5 | 98.652 [98.577 ; 98.789] | 50.803 [50.719 ; 50.865] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | 0.616 [0.605 ; 0.624] | 0.484 [0.479 ; 0.491] | 0.106 [0.105 ; 0.106] | 45.089 [45.039 ; 45.257] | 0.000 [0.000 ; 0.000] | 0.000 [0.000 ; 0.000] | - | - | - | 2060.22 Mo |

Notes : 'total' = duree de la simulation vue de l'exterieur (sans les scripts Python). Le cout d'un workflow ad-hoc = total + Python ad-hoc. Sans `fsync`, le temps d'ecriture est celui vu par l'application (copie dans le cache du systeme) ; avec `fsync` c'est le temps de persistance.
