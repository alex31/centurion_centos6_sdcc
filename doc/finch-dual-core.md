# CPU6 et Finch sur deux cœurs

Le moteur expérimental divise presque par deux le temps de `XSIEVE` et de `RUNTESTS` sur un i9-12900HK. Le test de formatage et de transfert Finch prend en revanche 36 à 37 % de temps en plus qu’avec l’émulateur publié. Les quatre charges produisent les résultats attendus.

## Mesures

Temps écoulé médian de huit passages par variante, en millisecondes. Ces mesures comparent le prototype `0510044` au cœur `09dd418`, avec les mêmes sondes et l’horloge Finch historique (`legacy`). Les mesures à 3 600 tr/min sont consignées séparément. [Finch à 5 MHz en temps réel](finch-realtime.md)

| Charge | Publié | Branche, série | Fenêtres sur un cœur (`inline`) | Deux cœurs (`dual`) | Écart dual / publié |
| --- | ---: | ---: | ---: | ---: | ---: |
| `SDCC.XSIEVE` sous CENTOS | 516,8 | 576,6 | 372,4 | 256,1 | −50,4 % |
| `RUNTESTS` sous CENTOS | 1 108,4 | 1 211,1 | 797,5 | 572,5 | −48,4 % |
| Formatage et E/S Finch, pas-à-pas | 55,9 | 70,4 | 84,1 | 76,2 | +36,4 % |
| Même programme disque, par tranches | 44,9 | 55,6 | 69,5 | 61,6 | +37,2 % |

Le mode `inline` exécute sur le cœur du CPU6 les mêmes fenêtres et les mêmes reprises que `dual`. Passer de `inline` à `dual` réduit encore le temps de 31,2 % sur le crible et de 28,2 % sur les régressions. La différence avec le moteur publié comprend donc le regroupement des calculs Finch et leur exécution en parallèle. Le mode `serial` de la branche partage le binaire et le profil PGO du prototype. La colonne « Publié » sert de référence pour une décision de remplacement.

Les mesures utilisent GCC 15.2, `-O3 -march=native` et le PGO propre à chaque construction, entraîné sur le démarrage et le crible. Le CPU6 est fixé au CPU logique 2 et le worker au CPU logique 4, deux cœurs physiques performants distincts. L’ordre des variantes est équilibré. Le chrono des applications va de la commande au marqueur de fin. Le chrono disque couvre l’exécution du programme invité. La version par tranches effectue 48 appels de 100 000 microcycles, puis rejoint en pas-à-pas le même point de retour. L’allocation de l’image, sa vérification et le lancement du processus sont hors du chrono disque.

Sur l’invocation qui démarre CENTOS et lance les deux applications, le mode dual consomme environ 1,53 seconde de CPU cumulée par seconde écoulée. Sur 164 millions de fronts, il valide environ 154,2 millions de fronts précalculés. Avec le disque actif par tranches, il en valide environ 3,67 millions sur 5,24 millions. La différence de travail utile par fenêtre et les reprises aux frontières d’E/S limitent le gain. Les colonnes de temps CPU et de fenêtres du CSV couvrent l’invocation entière et sont communes aux deux applications mesurées dans le même processus. [128 observations brutes](finch-dual-core.csv)

## Ordre des événements

Le worker utilise une copie des registres, du séquenceur et des 4 Kio de RAM du Finch. Il prend une copie du signal de fin DMA. Il parcourt au plus 4 096 fronts et s’arrête avant un mot de microcode susceptible de déclencher ou de modifier le DMA, ou avant une écriture sur la piste. Le CPU6 peut alors parcourir l’intervalle certifié pendant que le worker prépare l’intervalle suivant. La RAM système, les accès DMA et les écritures sur l’image restent sous l’autorité du thread CPU6.

Une lecture ou écriture MMIO Finch, un reset, un montage ou éjection, un changement de fin DMA et l’échantillonnage de fin de tranche rétablissent l’état à la date du CPU6. Si un événement tombe au milieu d’une fenêtre, le thread CPU reprend le Finch depuis le dernier état validé et rejoue les seuls fronts écoulés. Le DMA actif et les fenêtres interrompues utilisent temporairement l’horloge série. Le code se fonde sur les mots de la ROM chargée. [Ordonnanceur Finch](../emulator/finch-worker.cpp)

## Fidélité observée

- La suite `tests-emulator-cpp` passe, y compris les sondes de périphériques, le formatage Finch, Telnet, Kermit, Web, le débogueur, les 1 229 nombres premiers et les 44 tests CENTOS.
- Le test différentiel compare l’état observable du CPU6 à chacun des 5 237 569 fronts du programme disque. Il compare les **13 350 octets DMA** avec leur horodatage, leur adresse physique, le sens et la valeur, et vérifie leur valeur en RAM. Il compare les registres, le séquenceur et la RAM Finch à des bornes irrégulières ainsi que les images disque finales.
- Une seconde séquence compare 470 000 fronts et provoque des accès MMIO, une IRQ du bus, des resets et un remplacement de disque sur des fronts précis. Les deux séquences passent également sous ThreadSanitizer et avec le décodeur générique. [Sonde différentielle](../tests/cpp-finch-sync.cpp)
- La référence JavaScript termine le test de secteur aux mêmes fronts que le C++, soit 5 237 569 en montage initial et 5 345 089 en montage tardif. Les deux images sont comparées octet par octet pour chaque scénario.

Le modèle conserve le protocole de la carte étudiée, dont l’échange de commande/données à F800 et le statut/reset à F801. La branche garde le câblage IRQ du modèle publié. Le test d’IRQ utilise un périphérique de test sur le bus. Le projet de rétro-ingénierie signale lui-même des incertitudes sur les interruptions de la carte FFC physique. [Interface et schéma de la carte FFC](https://github.com/Nakazoto/CenturionComputer/wiki/FFC-Board)

La fidélité temporelle absolue a une limite quantifiable. CDC spécifie 13 440 horloges d’octet par tour et 3 600 tr/min, soit 16,67 ms par tour. Les deux moteurs Centurion avancent de huit fronts CPU par octet, soit 107 520 fronts par tour. À la cadence nominale de 5 MHz du modèle cela donne **21,504 ms par tour**. Les comparaisons valident la conservation de la chronologie du modèle de référence. Une mesure sur une carte physique reste nécessaire pour qualifier électriquement les échanges. [Spécification CDC 9410](https://bitsavers.org/pdf/cdc/discs/finch/7765331A_9410-1F_Finch_Product_Specification_Oct80.pdf#page=9)

## Reproduction

Depuis la branche expérimentale de la distribution, préparer le SDK, le firmware et l’image d’applications comme dans le README. Les commandes suivantes construisent le prototype et un témoin avec le code du cœur publié et les sondes de cette branche.

```sh
make -j6 emulator-cpp
make -j6 tests-emulator-cpp
run/cpu6-bare-sdcc --gc-sections tests/finch.c -o build/out/finch-benchmark.bin

reference_dir="$(mktemp -d)"
git worktree add --detach "$reference_dir/core" 09dd418
ref_out="$PWD/build/out/finch-benchmark-reference"
make -j6 -C "$reference_dir/core" ROOT="$PWD" OUT="$ref_out" \
    FIRMWARE_JSON="$PWD/build/inputs/firmware.json" \
    "$ref_out/cpp-hawk-boot" "$ref_out/cpp-finch-probe"
python3 tests/bench-finch-worker.py --baseline "$ref_out" \
    --finch-program build/out/finch-benchmark.bin --out build/out/finch-timings.csv \
    --cpu 2 --worker-cpu 4 --rounds 8
```

Le firmware utilisé a pour SHA-256 `0ab30b90fbb6412cad07c7906f32e6f88b81526b8d5702a4d4d186d7749779bc`. L’image CENTOS a pour SHA-256 `72b691fcc798954a203d64fac2575fa90de74bff3052701ef9d569dc873026af`. Le programme Finch a pour SHA-256 `c7f179bafde310a5f92f12b4ae2d4c62cee10f19637499abfb50153cc91b64da`.
