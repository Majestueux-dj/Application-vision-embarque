# OpenCV allege : l'appli n'utilise que core, imgproc et imgcodecs.
# On retire ce qui tire des grosses dependances (GTK, GStreamer, Python,
# exemples...). Retirer une option absente ne fait rien, donc pas de risque
# si la liste par defaut change d'une version a l'autre.
PACKAGECONFIG:remove = "gtk gstreamer gphoto2 python3 samples tbb gapi libav"
