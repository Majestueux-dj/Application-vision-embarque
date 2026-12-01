#ifndef CAMERA_H
#define CAMERA_H

#include "image.h"

#define NB_BUFFERS 4

typedef struct {
    int fd;
    int mode_test;                // 1 = mire generee, pas de vraie camera

    void *buffers[NB_BUFFERS];    // memoire du driver (mmap)
    size_t tailles[NB_BUFFERS];
    int nb_buffers;
    int streaming;

    int largeur;
    int hauteur;
    int octets_par_ligne;
    int format;

    // mode test seulement
    int fps;
    double prochaine_image_ms;
    unsigned long compteur;
} Camera;

int camera_ouvrir(Camera *cam, const char *device, int largeur, int hauteur, int fps);
int camera_ouvrir_test(Camera *cam, int largeur, int hauteur, int fps);

// 0 = image ok, 1 = pas d'image (timeout), -1 = erreur
int camera_lire(Camera *cam, Image *img, int timeout_ms);

void camera_fermer(Camera *cam);

#endif
