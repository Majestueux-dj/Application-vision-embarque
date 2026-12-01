#!/bin/bash
# Lance le conteneur de build Yocto.
#
#   YOCTO_WORKDIR=/chemin/vers/un/disque ./run.sh            -> shell dans le conteneur
#   YOCTO_WORKDIR=/chemin/vers/un/disque ./run.sh <commande> -> lance la commande
#
# YOCTO_WORKDIR = dossier ou vont les couches, les telechargements, le cache
# et le build. Prevoir environ 150 Go libres.
#
# Dans le conteneur :
#   /work/vision-app  = ce depot (sources de l'appli + meta-vision)
#   /work/yocto       = YOCTO_WORKDIR
set -e

ICI="$(cd "$(dirname "$0")" && pwd)"
DEPOT="$(cd "$ICI/../.." && pwd)"
IMAGE="vision-yocto:scarthgap"

if [ -z "$YOCTO_WORKDIR" ]; then
    echo "Erreur : YOCTO_WORKDIR n'est pas defini."
    echo "Exemple : YOCTO_WORKDIR=/media/\$USER/ssd/yocto-vision $0"
    exit 1
fi
mkdir -p "$YOCTO_WORKDIR"

# construit l'image Docker la premiere fois
if ! docker image inspect "$IMAGE" >/dev/null 2>&1; then
    docker build -t "$IMAGE" \
        --build-arg UID="$(id -u)" --build-arg GID="$(id -g)" "$ICI"
fi

if [ $# -eq 0 ]; then
    set -- bash
fi

# seccomp et apparmor "unconfined" : BitBake utilise des user namespaces
# pour couper le reseau pendant les taches, et Docker les bloque par defaut.
docker run --rm -it \
    --security-opt seccomp=unconfined \
    --security-opt apparmor=unconfined \
    -v "$DEPOT":/work/vision-app \
    -v "$YOCTO_WORKDIR":/work/yocto \
    -w /work/yocto \
    "$IMAGE" "$@"
