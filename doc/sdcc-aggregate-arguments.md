# Structures C passées par valeur sur CPU6

Au commit SDCC `27c48a8`, le port place les octets de la structure au début d’un emplacement de pile de taille `(sizeof(T) + 1) & ~1`. Une structure de taille impaire laisse son octet de bourrage à la fin de l’emplacement. Un paramètre scalaire d’un octet conserve sa place dans l’octet faible du mot ABI. L’appelant calcule l’adresse source avant de déplacer S et applique le déplacement littéral de `IPUSH_VALUE_AT_ADDRESS`. Une expression telle que `*p++` fournit son adresse et évalue le pointeur une seule fois.

La comparaison porte sur deux unités C compilées à `-O1`, avec et sans le LTO du port. L’assembleur témoin et le CPU6 microcodé sont ceux du pilote de boucles. Le chronomètre commence au JSR de l’appelant et finit au retour. Il inclut la copie de l’argument, l’appel C, le parcours et la modification de la copie, les deux épilogues et le résultat. Les tailles ci-dessous sont celles de l’image nue finale. La référence antérieure `0c0e11d` rejetait ces appels à la compilation.

| Octets de structure | Transferts directs sans LTO (µcycles / octets image) | CPY sans LTO | Stratégie retenue à -O1 | Avec LTO (µcycles / octets image) |
| ---: | ---: | ---: | --- | ---: |
| 1 | 964 / 162 | 1 062 / 172 | Directe | 964 / 162 |
| 2 | 1 236 / 170 | 1 348 / 182 | Directe | 1 236 / 170 |
| 3 | 1 441 / 166 | 1 506 / 171 | Directe | 1 434 / 166 |
| 6 | 2 087 / 169 | 2 133 / 171 | Directe | 2 080 / 169 |
| 7 | 2 343 / 176 | 2 342 / 171 | CPY | 2 335 / 171 |
| 8 | 2 538 / 174 | 2 551 / 171 | Directe | 2 531 / 174 |
| 9 | 2 794 / 181 | 2 760 / 171 | CPY | 2 753 / 171 |
| 12 | 3 440 / 184 | 3 387 / 171 | CPY | 3 380 / 171 |

Pour isoler la sélection, deux builds de mesure ont forcé chaque stratégie sur les tailles 1 à 16 avec le même appelant et le même appelé. Les transferts directs empilent les mots en ordre inverse. Pour les tailles impaires, le générateur lit séparément l’octet terminal pour rester dans les limites de l’objet. Pour les grandes structures, Y est sauvegardé au-dessous de l’argument, S est pris en compte pour calculer exactement la destination, et CPY reçoit `sizeof(T) - 1`. En optimisation de taille, 8 octets utilisent aussi CPY. [Comparaison complète](sdcc-aggregate-costs.csv)

Le banc natif a vérifié 816 appels à `-O1` couvrant les tailles 1 à 16 et 129, avec les deux modes de lien. Il inclut une source locale sur la pile, deux scalaires encadrant la structure, un passage par pointeur de fonction, des tableaux indexés dans les deux sens et une écriture dans le paramètre. Un appelé assembleur relève les octets et les positions de pile du vrai appelant C. Un appelant assembleur fournit à son tour la pile de référence au vrai appelé C. La sonde vérifie le résultat, la RAM source et ses gardes, ainsi que X, Y, Z et S après le retour. Les configurations `-O0` et `-Os` ont chacune réussi 192 appels supplémentaires. Un contrôle temporaire a aussi imposé à l’IR des déplacements de +17 et −19 octets, en compensant la base source, et a vérifié 192 appels.

Depuis la racine du dépôt expérimental, avec le SDK et le pack firmware du projet, le banc se reproduit ainsi.

```sh
OUT="$PWD/build/out/loop-lab/native"
make -C emulator -f ../tests/loop-pilot/probe.mk -j8 OUT="$OUT" PGO=0 \
    FIRMWARE_JSON="$PWD/build/inputs/firmware.json" "$OUT/cpp-loop-probe"
python3 tests/sdcc-aggregate-arguments.py --sizes 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 129
```

La suite habituelle `tests/sdcc-cpu6-language.py` vérifie également des appels de tailles 3 et 12, avec et sans LTO, sur le cœur d’instructions C et le moteur microcodé JS.
