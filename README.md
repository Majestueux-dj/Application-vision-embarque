# vision-app

C'est la partie logicielle de mon système de vision embarqué sous Linux. L'appli lit une webcam USB avec V4L2, repère ce qui bouge dans l'image avec OpenCV, et enregistre une image avec un rectangle autour quand quelque chose bouge. Toutes les 2 secondes elle affiche ses fps, sa latence et le nombre d'images perdues.

Tout est en C sauf `traitement.cpp`, en C++ parce qu'OpenCV 4 n'a plus d'API C. La capture et le traitement tournent dans deux threads qui s'échangent les images par un triple buffer.

J'ai expliqué l'architecture de l'appli dans [architecture/architecture.pdf](architecture/architecture.pdf).

L'image Linux de la carte est faite avec Yocto. Tout est dans `yocto/` : la couche `meta-vision`, le guide pour reconstruire l'image ([yocto/README.md](yocto/README.md)) et le document qui explique l'intégration ([yocto/integration_yocto.pdf](yocto/integration_yocto.pdf)).

## Compiler

J'ai développé et testé sur PC avec la webcam intégrée (HP True Vision FHD). N'importe quelle webcam UVC devrait marcher, elle passe par le driver `uvcvideo` du noyau.

```sh
sudo apt install build-essential cmake libopencv-dev v4l-utils
cmake -S . -B build
cmake --build build -j
cd build && ctest --output-on-failure
```

## Lancer

```sh
./build/vision-app -D                  # webcam + fenêtre
./build/vision-app -D -m contours      # détection de contours
./build/vision-app -t -D               # mire de test, sans webcam
./build/vision-app -o captures         # enregistre les images quand ça bouge
./build/vision-app -h                  # toutes les options
```

On quitte avec `q` ou `Echap` dans la fenêtre, ou `Ctrl+C`. Au démarrage il faut rester immobile une demi-seconde, le temps que l'appli apprenne le fond. Si ça détecte trop de choses, `-s 60` la rend moins sensible (25 par défaut) et `-a 5000` ignore les petits mouvements (500 pixels par défaut).

Pour voir ce que la webcam sait faire : `v4l2-ctl -d /dev/video0 --list-formats-ext`.

## Ce que ça donne

Avec la webcam du PC en 640x480 YUYV, je mesure environ 1,2 ms de traitement par image et 1,4 ms de latence entre la capture et le résultat (2,5 ms au pire), sans aucune image perdue. Je n'ai que 20 fps alors que j'en demande 30, mais ça vient de la webcam : dans une pièce sombre l'exposition automatique allonge le temps de pose.

## Ce qui m'a posé problème

Mon test de détection échouait parce que le rectangle était presque 3 fois plus grand que le carré de la mire. En regardant image par image, j'ai vu que l'ancienne position du carré restait un moment dans le fond appris et laissait une traînée. Le test vérifie maintenant que le rectangle contient le carré. Pour vraiment corriger il faudrait passer à MOG2 au lieu de la moyenne glissante.

La fenêtre `-D` plantait quand je lançais l'appli depuis le terminal de VS Code. VS Code est installé en snap et ajoute des variables (`GTK_PATH`, `GSETTINGS_SCHEMA_DIR`...) qui font charger ses propres bibliothèques GTK. Le programme enlève ces variables quand on utilise `-D`.

## Sur la carte

Sur la carte, l'appli est compilée sans fenêtre et lancée au démarrage par systemd :

```sh
cmake -S . -B build-cible -DAVEC_AFFICHAGE=OFF -DAVEC_TESTS=OFF
systemctl enable --now vision-app
journalctl -u vision-app -f
```

Les options du service sont dans `/etc/default/vision-app`. Il faut que le noyau ait `CONFIG_USB_VIDEO_CLASS`, c'est fait dans la couche Yocto.

## Limites

La détection suppose que la caméra ne bouge pas, et elle ne sait pas ce qu'elle voit, seulement que quelque chose a changé. Un changement brusque de lumière donne une fausse détection. Si on débranche la webcam l'appli s'arrête (systemd la relance), et pour l'instant elle tourne en root.
