# Bascule de vitesse du Finch

Sur la console Web native, **Real time (5 MHz)** utilise un thread d’émulation. **Maximum speed** dispose d’un second thread pour le Finch. Le changement s’effectue sur la boucle d’événements du serveur, à l’état exact du CPU6. La session CENTOS, les registres et le transfert DMA en cours sont conservés. Une vitesse personnalisée cadencée utilise aussi un seul thread.

Les deux vitesses peuvent sauter des périodes complètes de la boucle d’attente. Le moteur vérifie les sources et destinations des trois mots de microcode, les entrées DMA et disque, puis la récurrence des registres, de l’ALU et de l’automate de timing avec la PROM réellement chargée. Il calcule la rotation, l’index, le compteur de secteur et le reste d’horloge fractionnaire à la date d’observation. Si le test de périodicité échoue, l’émulation reprend les fronts ordinaires. Un accès MMIO ou DMA fait également patienter le worker pendant une fenêtre avant de recommencer à anticiper.

## Mesures sur i9-12900HK

Comparaison avec le serveur publié `c2343c0` (moteur `cf6400d`), à 3 600 tr/min. Les mesures en vitesse maximale sont les médianes de huit passages alternés par version, en laissant Linux placer les threads. GCC 15.2 compile les deux moteurs avec `-O3 -march=native` et leurs profils par défaut respectifs. Le SDK local permet au nouveau profil d’inclure des E/S Finch sur une image de travail.

| Charge à vitesse maximale | Version publiée | Adaptative | Temps économisé |
| --- | ---: | ---: | ---: |
| `SDCC.XSIEVE` sous CENTOS | 269,4 ms | 237,8 ms | 11,8 % |
| `RUNTESTS` sous CENTOS | 649,0 ms | 490,7 ms | 24,4 % |
| Formatage et E/S Finch, pas-à-pas | 89,2 ms | 43,1 ms | 51,7 % |
| Même programme Finch, par tranches | 72,5 ms | 30,8 ms | 57,4 % |

Sur l’invocation qui démarre CENTOS et lance les deux commandes, le temps CPU cumulé passe de 1,83 à 0,86 s. Les transferts et les calculs invités produisent les mêmes résultats. [Mesures individuelles](finch-adaptive.csv)

Un contrôle supplémentaire entraîne aussi le moteur publié sur les **mêmes programmes Hawk et Finch**. Sur six passages par version, l’écart en faveur du moteur adaptatif reste de 16 % sur le crible, 25 % sur les régressions et 54 % sur le disque par tranches. Le gain mesuré comprend donc un effet du nouvel ordonnanceur même à corpus d’entraînement commun.

Au prompt `CRT0 READY`, la consommation médiane à 5 MHz passe de **21,3 % à 11,2 %** d’un processeur logique. Un client WebSocket a relevé les microcycles et l’état du worker pendant quatre intervalles d’au moins quatre secondes par version en temps réel, avec transitions vers la vitesse maximale et retour. Le processus adaptatif avait un thread en temps réel et deux en vitesse maximale. La fréquence mesurée en temps réel était de 5,00 MHz pour la version adaptative.

Sur une image Finch de travail, trois formatages suivis d’une écriture et de la relecture des 29 secteurs ont pris **5,66 s** dans les deux versions en temps réel, pour **28 283 149 microcycles et 75 894 octets DMA**. Le temps CPU cumulé médian passe de **2,07 à 0,93 s**. Sur trois exécutions, 20 des 849 tranches dépassaient 20 ms avec le serveur publié, contre 0 avec le nouveau moteur. La mesure porte sur la boucle Asio réelle avec le disque actif. Le délai des callbacks dépend aussi de la charge de l’hôte.

## Vérification

La suite `make tests-emulator-cpp` vérifie les contrôles Web, les changements en pause, la persistance de la session, les 44 applications de régression et les E/S sur disque. La sonde différentielle compare le CPU6 sur chaque front du programme disque et les 13 350 octets DMA (date, adresse, sens et valeur) avec l’émulation série. Elle alterne les deux modes en cours de transfert, vérifie les compteurs d’index et de secteur, et exerce le bus par tranches sans observateur rapide supplémentaire, avec une demande Hawk concurrente ou un remplacement du disque en plein DMA. Les tests couvrent les deux cadences Finch. Le décodeur générique GCC 13 et le test sous ThreadSanitizer passent également.

Pour reproduire les mesures de vitesse maximale, utiliser le même binaire invité et fournir le répertoire des sondes de la version publiée.

```sh
make -j6 emulator-cpp
run/cpu6-bare-sdcc --gc-sections tests/finch.c -o build/out/finch-benchmark.bin
python3 tests/bench-finch-worker.py --adaptive --rounds 8 \
    --baseline /chemin/vers/sondes-c2343c0 \
    --finch-program build/out/finch-benchmark.bin --out build/out/finch-adaptive.csv
```
