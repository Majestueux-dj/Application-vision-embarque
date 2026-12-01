#!/bin/bash
# Note le commit exact de chaque couche dans yocto/layers.lock.
# A lancer DANS le conteneur, apres un build qui marche, puis commiter
# layers.lock. setup.sh remettra ensuite les couches sur ces commits.
set -e
cd /work/yocto
LOCK=/work/vision-app/yocto/layers.lock

: > "$LOCK"
for nom in poky meta-openembedded meta-raspberrypi; do
    if [ -d "$nom" ]; then
        echo "$nom $(git -C "$nom" rev-parse HEAD)" >> "$LOCK"
    fi
done
cat "$LOCK"
