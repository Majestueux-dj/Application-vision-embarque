#ifndef IMAGE_H
#define IMAGE_H

#include <stddef.h>

// inclus aussi dans traitement.cpp, d'ou le extern "C"
#ifdef __cplusplus
extern "C" {
#endif

#define FORMAT_YUYV  1   // brut, 2 octets par pixel
#define FORMAT_MJPEG 2   // jpeg compresse par la webcam

typedef struct {
    unsigned char *data;
    size_t taille;            // octets utiles
    size_t taille_max;        // octets alloues (le buffer est reutilise)
    int largeur;
    int hauteur;
    int octets_par_ligne;     // bytesperline V4L2, peut etre > largeur*2
    int format;
    unsigned long numero;
    double temps_capture_ms;  // CLOCK_MONOTONIC, pour mesurer la latence
} Image;

double temps_ms(void);   // dans camera.c

#ifdef __cplusplus
}
#endif

#endif
