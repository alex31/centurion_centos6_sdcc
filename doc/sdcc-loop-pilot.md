# Pilote SDCC sur les boucles CPU6 à -O1 avec LTO

À 256 éléments, la branche expérimentale économise 14,1 % des microcycles sur la somme de mots, 90,1 % sur la copie d’octets et 29,7 % sur la recherche d’un octet absent. Sur la copie, le compilateur atteint le débit de la routine assembleur, avec un surcoût fixe de 102 microcycles pour les appels non vides. Le noyau de LIFE1D conserve une image de 1 025 octets et le même nombre de microcycles sur chacun des huit plateaux testés.

## Protocole

La distribution de référence est `4c8e4d3`, avec SDCC `56d3f06`. Le SDCC expérimental est `0c0e11d`. Les deux utilisent les outils EE200 `78ba665` et le CPU6 microcodé C++ `f882a52`. Le banc utilise les mêmes bibliothèques d’exécution et la même ROM pour les deux compilateurs. Le cœur natif utilise le décodage compilé de cette ROM. Le PGO hôte est désactivé pour la construction de la sonde.

Chaque image nue est construite avec `run/cpu6-bare-sdcc -O1 --lto --gc-sections --origin 2000`. Le pilote lance SDCC avec `-mcpu6 -S --std=c99 --opt-code-speed` pour chaque unité C, applique le LTO du port aux unités assembleur, puis assemble et lie. Un appelant assembleur commun assure une frontière d’ABI mesurable. Deux tests avec appelants C vérifient également l’importation réelle d’une fonction entre unités, grâce au rapport du LTO et à l’exécution du binaire.

La sonde compte les fronts du CPU6 entre le début du `JSR` et la première frontière d’instruction après le `RSR`. Ce nombre inclut l’entrée, les sauvegardes, les restaurations et le retour. Le CSV donne aussi le compteur depuis l’entrée de la routine, inférieur de 34 microcycles pour ces appels. Le chargement des arguments et l’initialisation de la machine précèdent les deux mesures. La taille d’image est le nombre exact d’octets du fichier lié. Pour les trois boucles du pilote, le démarrage et l’appelant occupent ensemble 57 octets.

La convention C est celle de la pile, avec des arguments sur mots, et B pour un résultat de 16 bits. À chaque appel, la sonde vérifie X, Y, Z et S après le retour, le résultat en B lorsque le type le définit, la parité et les 4 Kio de RAM qui contiennent les arguments, les données et leurs gardes. Python calcule les résultats et le contenu mémoire attendus. Les longueurs mesurées sont 0, 1, 2, 8, 32, 127, 256 et 511. La copie inclut les deux sens de recouvrement, les tampons identiques et les tampons disjoints. La recherche place la clé au début, au milieu, à la fin ou hors du tableau.

## Microcycles invités

Les colonnes assembleur mesurent les routines écrites pour le pilote avec la même ABI. La somme et la recherche utilisent le compteur X et `DCX`, après sauvegarde du lien de retour. La copie traite explicitement la taille zéro puis passe à `CPY` le nombre d’octets diminué de un.

| Éléments | Somme réf. | Somme exp. | Somme asm | Copie réf. | Copie exp. | Copie asm | Recherche absente réf. | Recherche exp. | Recherche asm |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 0 | 301 | 301 | 100 | 303 | 303 | 100 | 286 | 260 | 100 |
| 1 | 390 | 375 | 284 | 390 | 350 | 248 | 488 | 397 | 329 |
| 8 | 1 125 | 1 005 | 718 | 1 111 | 413 | 311 | 2 014 | 1 468 | 812 |
| 32 | 3 645 | 3 165 | 2 206 | 3 583 | 629 | 527 | 7 246 | 5 140 | 2 468 |
| 256 | 27 165 | 23 325 | 16 094 | 26 655 | 2 645 | 2 543 | 56 078 | 39 412 | 17 924 |
| 511 | 53 940 | 46 275 | 31 904 | 52 920 | 4 940 | 4 838 | 111 683 | 78 427 | 35 519 |

| Taille en octets | Somme | Copie | Recherche |
| --- | ---: | ---: | ---: |
| Binaire final de référence | 92 | 92 | 110 |
| Binaire final expérimental | 90 | 85 | 99 |
| Binaire final assembleur | 81 | 76 | 93 |
| Fonction de référence | 35 | 35 | 53 |
| Fonction expérimentale | 33 | 28 | 42 |
| Fonction assembleur | 24 | 19 | 36 |

## Décisions du backend

- **Somme.** L’addition écrit l’accumulateur directement dans Z lorsque B est mort. Cela élimine un transfert et économise 15 microcycles par mot. Le code émis conserve une écriture de temporaire sur la pile dans la boucle. Le coût marginal mesuré est de 105 microcycles par mot en référence, 90 sur la branche et 62 en assembleur.
- **Copie.** Le générateur reconnaît, dans l’IR, le test de longueur, le chargement, l’écriture, les deux avancées et le retour de boucle. Il exige un accès ordinaire à un octet et les registres compatibles avec `CPY`. La copie croissante conserve le résultat du C en cas de recouvrement. Le générateur rétablit les pointeurs encore utilisés en sortie. Le LTO sait importer cette instruction dans un appelant C. Le coût marginal passe de 103 à 9 microcycles par octet. La routine manuelle économise encore de la pile, des sauvegardes et des transferts à l’entrée.
- **Recherche.** Pour deux octets tous deux signés ou tous deux non signés, `SUBB` fournit directement le drapeau zéro de l’égalité. L’opérande droit à usage unique peut rester dans BL. La comparaison signée/non signée conserve les promotions C. Pour une clé absente, le coût marginal passe de 218 à 153 microcycles par octet. L’assembleur atteint 69 en chargeant la clé une fois avant la boucle et en combinant la lecture et l’incrément du pointeur.
- **Retour void.** L’analyse des registres peut libérer B à un retour C dont le type est connu comme `void`. Sans cette modification, la première variante `CPY` prenait 316 microcycles pour zéro octet et 2 658 pour 256. Essayer le test de longueur dans B donnait 303 et 2 660. La version retenue fait 303 et 2 645.

Sur le compilateur de référence, `--cpu6-simple-allocation` donne des binaires identiques octet pour octet pour les trois boucles. À 256 éléments, désactiver la réallocation A/B fait passer la recherche absente de 56 078 à 57 870 microcycles. Désactiver l’auto-incrément fait passer la somme de 27 165 à 33 821 et la copie de 26 655 à 34 079. Dans les deux essais, les autres boucles produisent les mêmes binaires que la référence.

## Généralisation et régressions

| Cas indépendant | Référence | Expérimental | Observation |
| --- | ---: | ---: | --- |
| Copie avec réutilisation des deux pointeurs, 256 octets | 22 908 | 2 768 | Les deux adresses finales et le contenu des tampons sont corrects |
| Appel C à la copie depuis une autre unité, 256 octets | 27 050 | 3 040 | Le LTO importe la copie et le programme utilise son résultat mémoire |
| Copie volatile, 256 octets | 34 079 | 30 239 | Les lectures/écritures individuelles restent dans la boucle |
| Comptage des différences de deux tableaux volatils, 256 octets | 81 444 | 71 716 | Comparaison de deux octets |
| Comptage signé, 256 octets, clé 0xff | 78 794 | 46 354 | Les valeurs négatives sont incluses |
| Comptage de signed char contre unsigned char, même entrée | 67 858 | 67 858 | La comparaison par promotions C donne zéro occurrence |
| Somme de contrôle avec rotation et XOR, 256 mots | 105 082 | 105 082 | Le LTO importe la fonction de mélange |
| LIFE1D, une génération de 69 cellules | 3 767–3 771 | 3 767–3 771 | Huit plateaux vérifiés cellule par cellule, images de 1 025 octets |

Sur les 272 entrées comparables au réglage par défaut, 198 sont plus rapides, 70 ont le même coût et 4 sont plus lentes. Ces quatre entrées sont les quatre placements mémoire de la copie d’un seul octet avec réutilisation des deux pointeurs. Elle coûte **473 microcycles contre 468** et son binaire passe de 102 à 101 octets. Dès deux octets, elle coûte 482 microcycles contre 556. Les durées de ce banc mesurent l’exécution invitée des fonctions examinées. La charge CENTOS interactive ne fait pas partie du pilote.

Deux exécutions indépendantes du banc ont donné les mêmes 832 lignes de mesures et des images identiques. Les suites existantes `sdcc-cpu6-regression` (44 exécutions sur chacun des deux cœurs de référence), `sdcc-lto`, `sdcc-loop-strength`, `sdcc-rhs-forwarding`, `sdcc-byte-arithmetic` et `cpu6-ab-allocation` sont passées sur la version finale. [Mesures CSV de tous les cas](sdcc-loop-pilot.csv)

## Reproduction

Utiliser deux checkouts, chacun doté de son SDK construit avec `python3 build/build-toolchain.py`. Depuis le checkout expérimental, définir `REF` comme le chemin absolu de la distribution de référence et fournir le pack firmware habituel. Le pack utilisé ici a l’empreinte SHA-256 `0ab30b90fbb6412cad07c7906f32e6f88b81526b8d5702a4d4d186d7749779bc`. Les binaires, les cartes, l’assembleur après LTO, les rapports LTO et les compteurs sont produits sous `build/out/loop-lab`.

```sh
FIRMWARE="$PWD/build/inputs/firmware.json"
SPEC="$PWD/swext/centurion-js/src/firmware-spec.json"
OUT="$PWD/build/out/loop-lab/native"
make -C emulator -f ../tests/loop-pilot/probe.mk -j8 OUT="$OUT" PGO=0 \
    FIRMWARE_JSON="$FIRMWARE" "$OUT/cpp-loop-probe"

python3 tests/loop-pilot/measure.py --tag reference --driver "$REF/run/cpu6-bare-sdcc" \
    --firmware "$FIRMWARE" --spec "$SPEC"
python3 tests/loop-pilot/measure.py --tag experiment --variants default --expect-cpy \
    --firmware "$FIRMWARE" --spec "$SPEC"
```
