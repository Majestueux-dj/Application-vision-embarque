SUMMARY = "Acquisition video V4L2 et detection de mouvement avec OpenCV"
DESCRIPTION = "Lit une webcam UVC, detecte le mouvement et enregistre des \
images annotees. Lance au demarrage par systemd."
LICENSE = "MIT"
LIC_FILES_CHKSUM = "file://LICENSE;md5=2f03ee5783692342656376807fc4c531"

# Les sources viennent du depot git local, monte dans le conteneur Docker
# sur /work/vision-app (voir docker/run.sh). Seul ce qui est commite sur la
# branche main est compile, pas les modifs en cours.
SRC_URI = "git:///work/vision-app;protocol=file;branch=main"

# AUTOREV = dernier commit de main a chaque build.
# Pour figer une version (livraison), remplacer par le hash du commit.
SRCREV = "${AUTOREV}"
PV = "0.1+git"

S = "${WORKDIR}/git"

# opencv pour compiler (headers + libs dans le sysroot)
DEPENDS = "opencv"

inherit cmake systemd

# pas d'ecran sur la carte, et les tests tournent sur PC
EXTRA_OECMAKE = "-DAVEC_AFFICHAGE=OFF -DAVEC_TESTS=OFF"

SYSTEMD_SERVICE:${PN} = "vision-app.service"
SYSTEMD_AUTO_ENABLE = "enable"

do_install:append() {
    install -d ${D}${systemd_system_unitdir}
    install -m 0644 ${S}/systemd/vision-app.service ${D}${systemd_system_unitdir}/

    install -d ${D}${sysconfdir}/default
    install -m 0644 ${S}/systemd/vision-app.default ${D}${sysconfdir}/default/vision-app
}

# le fichier d'options n'est pas ecrase lors d'une mise a jour du paquet
CONFFILES:${PN} = "${sysconfdir}/default/vision-app"
