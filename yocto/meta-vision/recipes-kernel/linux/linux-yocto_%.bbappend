# Ajoute le driver des webcams USB (uvcvideo) au noyau linux-yocto
# (noyau utilise pour qemuarm64). Le fragment est fusionne avec la config
# de la machine au moment de do_kernel_configme.
FILESEXTRAPATHS:prepend := "${THISDIR}/files:"
SRC_URI:append = " file://uvc.cfg"
