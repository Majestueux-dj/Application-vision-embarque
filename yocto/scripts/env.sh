# A sourcer DANS le conteneur :   . /work/vision-app/yocto/scripts/env.sh
#
# Prepare l'environnement BitBake dans /work/yocto/build.
# La premiere fois, build/conf/ est cree a partir des modeles de meta-vision
# (local.conf.sample et bblayers.conf.sample). Ensuite build/conf/ existe et
# n'est plus touche : pour repartir des modeles, supprimer build/conf/.
export TEMPLATECONF=/work/vision-app/yocto/meta-vision/conf/templates/default
. /work/yocto/poky/oe-init-build-env /work/yocto/build
