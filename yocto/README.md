# Construire l'image Linux avec Yocto

Ce dossier sert à fabriquer la distribution Linux de la carte : un noyau avec le driver des webcams USB, un OpenCV allégé, systemd, un serveur ssh et l'application, qui démarre toute seule au boot. J'ai expliqué les choix (couche, recettes, configuration du noyau) dans [integration_yocto.pdf](integration_yocto.pdf). Ici je donne juste les étapes pour refaire l'image chez soi.

J'utilise Yocto Scarthgap (5.0, la version LTS). Par défaut l'image est faite pour `qemuarm64`, une carte ARM 64 bits émulée, comme ça on peut tout tester sans matériel. Le passage sur Raspberry Pi 4 est expliqué plus bas.

Tout le build se fait dans un conteneur Docker. Yocto est très sensible à la distribution de la machine, et avec le conteneur tout le monde a le même environnement.

Pour être honnête : la couche est vérifiée (BitBake la lit sans erreur et trouve toutes les recettes), mais je n'ai pas encore pu lancer le build complet chez moi, faute de place sur le disque.

## Ce qu'il faut avoir

Un Linux avec Docker (l'utilisateur doit être dans le groupe `docker`), environ 150 Go libres sur un disque (un SSD si possible), au moins 16 Go de RAM (32 c'est mieux, OpenCV est long à compiler) et une connexion internet, car le premier build télécharge plusieurs Go de sources.

Il faut aussi du temps : le premier build prend plusieurs heures. Les suivants ne prennent que quelques minutes grâce au cache.

## Récupérer le code

```bash
git clone https://github.com/Majestueux-dj/Application-vision-embarque.git vision-app
```

Je clone dans un dossier `vision-app` parce que c'est le nom que j'utilise dans la suite.

Attention, la recette de l'application va chercher le code dans ce dépôt git, sur la branche `main`. BitBake ne compile donc que ce qui est commité : si on modifie le code, il faut commiter avant de relancer le build.

## Entrer dans le conteneur

On choisit le dossier où Yocto va travailler (celui qui a les 150 Go), puis :

```bash
cd vision-app/yocto/docker
YOCTO_WORKDIR=/media/$USER/ssd/yocto-vision ./run.sh
```

La première fois, l'image Docker `vision-yocto:scarthgap` se construit, ça prend quelques minutes. On arrive ensuite dans un shell à l'intérieur du conteneur. Le dépôt y est monté dans `/work/vision-app` et le dossier de travail dans `/work/yocto`.

Le conteneur est supprimé quand on fait `exit`, mais tout ce qui est dans `/work/yocto` reste sur le disque : on peut le relancer quand on veut avec la même commande. Toutes les commandes qui suivent, jusqu'au SDK, se tapent dans le conteneur.

## Récupérer les couches Yocto

```bash
/work/vision-app/yocto/scripts/setup.sh
```

Le script clone `poky` et `meta-openembedded` (branche `scarthgap`) dans `/work/yocto`, puis les remet exactement sur les commits notés dans `layers.lock`. À la fin il affiche :

```
poky : 1397cd85032d
meta-openembedded : 96c2c78e13ff
```

Ce sont les commits avec lesquels j'ai vérifié la couche.

## Préparer le build

```bash
. /work/vision-app/yocto/scripts/env.sh
```

Il y a bien un point au début : le script doit être sourcé, pas exécuté, sinon les variables de BitBake ne restent pas dans le terminal.

On se retrouve dans `/work/yocto/build`. La première fois, `conf/local.conf` et `conf/bblayers.conf` sont copiés depuis les modèles de `meta-vision`. Dedans, j'ai mis la machine `qemuarm64`, systemd comme init, et pas de X11 ni de Wayland : il n'y a pas d'écran sur la carte, et sans ça OpenCV embarquerait GTK. Les téléchargements vont dans `/work/yocto/downloads`, le cache dans `/work/yocto/sstate-cache`, et `rm_work` supprime les fichiers temporaires au fur et à mesure pour gagner de la place. J'ai aussi laissé `debug-tweaks` (root sans mot de passe), pratique pour développer mais à enlever pour une vraie mise en service.

Pour vérifier que les couches sont bien vues :

```bash
bitbake-layers show-layers
```

On doit voir `core`, `yocto`, `yoctobsp`, `openembedded-layer` et `vision`.

Si on relance `env.sh` plus tard, il ne touche pas à la configuration existante. Pour repartir des modèles, il faut supprimer `/work/yocto/build/conf` avant.

## Lancer le build

```bash
bitbake vision-image
```

C'est l'étape longue. BitBake construit d'abord le compilateur croisé, puis le noyau, OpenCV, systemd et l'application, et il assemble l'image. S'il s'arrête sur une erreur, on corrige et on relance la même commande, il reprend là où il en était.

L'image arrive dans `tmp/deploy/images/qemuarm64/`.

Après un nouveau commit de l'application, pas besoin de tout refaire :

```bash
bitbake vision-app
bitbake vision-image
```

## Tester l'image dans QEMU

```bash
runqemu qemuarm64 nographic slirp
```

Avec `nographic`, la console de la carte s'affiche directement dans le terminal. Avec `slirp`, le réseau marche sans droits administrateur et le ssh de la carte est accessible depuis le conteneur sur `localhost:2222`.

On se connecte en `root`, sans mot de passe, et on vérifie :

```bash
uname -a                       # noyau aarch64
systemctl status vision-app    # le service est lancé au démarrage
journalctl -u vision-app       # ses logs
```

Il n'y a pas de webcam dans QEMU, donc le service s'arrête sur une erreur `/dev/video0` et systemd le relance toutes les 2 secondes. C'est normal. Pour voir que l'appli marche quand même, on arrête le service et on la lance avec la mire de test :

```bash
systemctl stop vision-app
vision-app -t -n 100
```

On doit voir passer les lignes `[stats]` puis `Fin : ... 100 traitées`.

Pour éteindre : `poweroff`. Si la carte ne répond plus : `Ctrl+A` puis `X`.

## Compiler l'appli avec le SDK

Pour recompiler l'application sans repasser par BitBake, on peut générer un SDK. Il contient le compilateur ARM et les bibliothèques de l'image, OpenCV compris, et recompile l'appli en quelques secondes.

```bash
bitbake vision-image -c populate_sdk
```

Ça produit un script d'installation dans `tmp/deploy/sdk/`. On l'installe puis on s'en sert :

```bash
sh tmp/deploy/sdk/poky-glibc-x86_64-vision-image-*-toolchain-*.sh -d /work/yocto/sdk -y
. /work/yocto/sdk/environment-setup-cortexa57-poky-linux

cd /work/vision-app
cmake -S . -B /work/yocto/build-arm -DAVEC_AFFICHAGE=OFF -DAVEC_TESTS=OFF
cmake --build /work/yocto/build-arm
file /work/yocto/build-arm/vision-app       # -> ELF 64-bit LSB ... ARM aarch64
```

Pour envoyer le binaire dans QEMU pendant qu'il tourne (depuis un autre terminal dans le conteneur) :

```bash
scp -P 2222 /work/yocto/build-arm/vision-app root@localhost:/tmp/
```

## Sur une vraie Raspberry Pi 4

Je ne l'ai pas encore essayé sur une vraie carte, mais avec la couche `meta-raspberrypi` la démarche est la suivante.

On récupère la couche en plus des autres et on l'ajoute :

```bash
/work/vision-app/yocto/scripts/setup.sh rpi
. /work/vision-app/yocto/scripts/env.sh
bitbake-layers add-layer /work/yocto/meta-raspberrypi
```

Dans `/work/yocto/build/conf/local.conf`, on remplace la ligne `MACHINE` et on ajoute deux lignes :

```
MACHINE = "raspberrypi4-64"
ENABLE_UART = "1"
LICENSE_FLAGS_ACCEPTED = "synaptics-killswitch"
```

`ENABLE_UART` active la console série, et la licence à accepter est celle du firmware Wi-Fi.

Ensuite `bitbake vision-image`. Sur la Raspberry Pi le noyau n'est pas `linux-yocto`, donc mon fragment `uvc.cfg` ne s'applique pas. Ce n'est pas grave : le driver webcam y est déjà compilé en module, et l'image l'installe (`kernel-module-uvcvideo`).

Pour flasher la carte SD depuis la machine hôte, on remplace `sdX` par la carte SD. Il faut bien vérifier avec `lsblk` avant, `dd` efface tout le disque visé :

```bash
cd $YOCTO_WORKDIR/build/tmp/deploy/images/raspberrypi4-64/
bzcat vision-image-raspberrypi4-64.rootfs.wic.bz2 | sudo dd of=/dev/sdX bs=4M conv=fsync status=progress
```

On branche la webcam USB, on démarre, et `vision-app` tourne avec la vraie caméra. `journalctl -u vision-app -f` permet de suivre les détections, et les images sont enregistrées dans `/var/lib/vision/`.

## Refaire exactement la même image

`layers.lock` garde le commit exact de chaque couche, et `setup.sh` remet toujours les couches sur ces commits. Deux personnes qui lancent le build obtiennent donc la même image.

Pour passer à des couches plus récentes, par exemple pour des correctifs de sécurité :

```bash
cd /work/yocto/poky && git checkout scarthgap && git pull
cd /work/yocto/meta-openembedded && git checkout scarthgap && git pull
# rebuild, test dans QEMU, et si tout marche :
/work/vision-app/yocto/scripts/freeze.sh
```

Puis on commite le nouveau `layers.lock`.

Pour l'application, la recette prend le dernier commit de `main` (`SRCREV = "${AUTOREV}"`). Pour une version livrée, il faudra remplacer `${AUTOREV}` par le hash du commit voulu dans `vision-app_git.bb`.

## La couche meta-vision fichier par fichier

| Fichier | Rôle |
|---|---|
| `conf/layer.conf` | Déclare la couche, sa priorité (10, au-dessus des couches standard) et sa compatibilité avec Scarthgap. Elle dépend de `meta-oe`, qui contient OpenCV et v4l-utils. |
| `conf/templates/default/local.conf.sample` | Configuration de départ du build (machine, systemd, pas de X11, dossiers de cache). |
| `conf/templates/default/bblayers.conf.sample` | Liste des couches utilisées. |
| `recipes-apps/vision-app/vision-app_git.bb` | Récupère l'application depuis git, la compile avec CMake (sans fenêtre ni tests), installe le binaire, le service systemd et `/etc/default/vision-app`. Le service est activé au démarrage. |
| `recipes-core/images/vision-image.bb` | L'image : démarrage minimal, `vision-app`, `v4l-utils`, serveur ssh dropbear, 512 Mo de libre pour les images enregistrées. |
| `recipes-kernel/linux/linux-yocto_%.bbappend` + `files/uvc.cfg` | Ajoute le driver des webcams USB (`CONFIG_USB_VIDEO_CLASS`) en dur dans le noyau. |
| `recipes-support/opencv/opencv_%.bbappend` | Retire d'OpenCV ce qui tire de grosses dépendances (GTK, GStreamer, Python, exemples). Il reste `eigen jpeg png tiff v4l libv4l`. |

À côté de la couche, `docker/` contient le `Dockerfile` (Ubuntu 24.04 avec les paquets demandés par Yocto) et `run.sh`, qui lance le conteneur avec les bons dossiers montés. `scripts/` contient `setup.sh`, `env.sh` et `freeze.sh`, utilisés plus haut.

## Si ça bloque

`User namespaces are not usable by BitBake` : sur Ubuntu 24.04 et plus récent, AppArmor bloque une fonction du noyau dont BitBake a besoin. Sur la machine hôte :

```bash
sudo sysctl kernel.apparmor_restrict_unprivileged_userns=0
```

Pour que ça tienne après un redémarrage, on met la ligne `kernel.apparmor_restrict_unprivileged_userns=0` dans `/etc/sysctl.d/60-yocto.conf`.

`Fetcher failure` sur vision-app : le dossier n'est pas un dépôt git, il n'y a pas de branche `main`, ou rien n'est commité.

Le build s'arrête sans message clair pendant OpenCV ou le compilateur : c'est souvent un manque de RAM. On baisse le parallélisme dans `local.conf` avec `BB_NUMBER_THREADS = "8"` et `PARALLEL_MAKE = "-j 8"`.

`No space left on device`, ou arrêt par `BB_DISKMON_DIRS` : le disque de `YOCTO_WORKDIR` est plein. On peut supprimer `build/tmp` (le cache permet de reconstruire vite), mais il faut surtout plus de place.

Une modif de l'application n'est pas prise en compte : elle n'est pas commitée, et BitBake ne compile que ce qui est sur `main`.

`permission denied` sur `/var/run/docker.sock` : l'utilisateur n'est pas dans le groupe docker. On fait `sudo usermod -aG docker $USER`, puis on se déconnecte et on se reconnecte.
