#ifndef PARTAGE_H
#define PARTAGE_H

/*
 * Echange des images entre le thread capture et le thread traitement.
 *
 * J'ai choisi un triple buffer plutot qu'une file FIFO : avec une file, si le
 * traitement est plus lent que la camera, les images s'accumulent et la latence
 * augmente. Ici on traite toujours la derniere image, et celles qu'on n'a pas
 * eu le temps de traiter sont juste comptees comme perdues.
 *
 *   capture     <- le thread capture ecrit dedans
 *   prete       <- derniere image complete, pas encore lue
 *   traitement  <- le thread traitement travaille dessus
 *
 * publier()  : echange capture <-> prete
 * attendre() : echange prete <-> traitement
 * (sous mutex, on echange les pointeurs, jamais les pixels)
 */

#include <pthread.h>

#include "image.h"

typedef struct {
    Image *capture;
    Image *prete;
    Image *traitement;
    Image images[3];

    int nouvelle;                     // 1 = "prete" pas encore lue
    int arret;
    unsigned long images_publiees;
    unsigned long images_perdues;

    pthread_mutex_t mutex;
    pthread_cond_t cond;
} Partage;

int partage_init(Partage *p);
void partage_detruire(Partage *p);

void partage_publier(Partage *p);

// retourne 1 si une nouvelle image est dans p->traitement, 0 si timeout ou arret
int partage_attendre(Partage *p, int timeout_ms);

void partage_arreter(Partage *p);
void partage_compteurs(Partage *p, unsigned long *publiees, unsigned long *perdues);

#endif
