#ifndef TRAITEMENT_H
#define TRAITEMENT_H

/*
 * Traitement d'image avec OpenCV.
 * OpenCV 4 n'a plus d'API C (IplImage / cvXxx ont ete supprimes), donc
 * traitement.cpp est en C++. Les fonctions sont en extern "C" pour pouvoir
 * les appeler depuis main.c.
 */

#include "image.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MODE_MOUVEMENT 0
#define MODE_CONTOURS  1
#define MODE_AUCUN     2   // pas de traitement, pour mesurer la capture seule

#define MAX_OBJETS 20

typedef struct {
    int x, y, largeur, hauteur;
} Rectangle;

typedef struct {
    int nb_objets;
    Rectangle objets[MAX_OBJETS];
    double activite;     // part des pixels actifs, entre 0 et 1
    double duree_ms;
} Resultat;

typedef struct {
    int mode;
    int seuil;            // mouvement : difference mini (0-255) / contours : seuil bas de Canny
    int aire_min;         // en pixels, pour ignorer le bruit
    int largeur_travail;  // on reduit l'image a cette largeur avant de traiter
} ParamsTraitement;

int traitement_init(ParamsTraitement params);

// dessiner = 1 si on a besoin de l'image annotee (affichage ou sauvegarde)
int traitement_image(const Image *img, int dessiner, const char *texte, Resultat *res);

int traitement_sauver(const char *chemin);
int traitement_afficher(void);           // touche appuyee ou -1
int traitement_affichage_dispo(void);    // 0 si compile sans highgui (cas de la carte)
void traitement_fin(void);

#ifdef __cplusplus
}
#endif

#endif
