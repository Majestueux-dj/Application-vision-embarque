SUMMARY = "Image minimale pour le systeme de vision embarque"
LICENSE = "MIT"

inherit core-image

# serveur ssh leger, pour se connecter a la carte
IMAGE_FEATURES += "ssh-server-dropbear"

IMAGE_INSTALL = " \
    packagegroup-core-boot \
    vision-app \
    v4l-utils \
    ${CORE_IMAGE_EXTRA_INSTALL} \
"

# Sur Raspberry Pi le noyau n'est pas linux-yocto : uvcvideo y est deja
# compile en module, il faut juste l'installer dans l'image.
IMAGE_INSTALL:append:rpi = " kernel-module-uvcvideo"

# 512 Mo de libre dans le rootfs pour les images enregistrees
IMAGE_ROOTFS_EXTRA_SPACE = "524288"
