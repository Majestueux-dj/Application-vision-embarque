#!/bin/bash
# Recupere les couches Yocto dans /work/yocto. A lancer DANS le conteneur.
#
#   ./setup.sh        -> poky + meta-openembedded (pour qemuarm64)
#   ./setup.sh rpi    -> en plus meta-raspberrypi (pour une Raspberry Pi 4)
#
# Si yocto/layers.lock existe, chaque couche est remise exactement sur le
# commit note dedans. C'est ce qui rend le build reproductible.
set -e

BRANCHE=scarthgap
LOCK=/work/vision-app/yocto/layers.lock
cd /work/yocto

recuperer() {
    nom=$1
    url=$2
    if [ ! -d "$nom" ]; then
        git clone -b "$BRANCHE" "$url" "$nom"
    fi
    if [ -f "$LOCK" ]; then
        rev=$(grep "^$nom " "$LOCK" | cut -d' ' -f2)
        if [ -n "$rev" ]; then
            git -C "$nom" fetch -q origin
            git -C "$nom" checkout -q "$rev"
        fi
    fi
    echo "$nom : $(git -C "$nom" rev-parse --short HEAD)"
}

recuperer poky https://git.yoctoproject.org/poky
recuperer meta-openembedded https://git.openembedded.org/meta-openembedded

if [ "$1" = "rpi" ]; then
    recuperer meta-raspberrypi https://git.yoctoproject.org/meta-raspberrypi
fi
