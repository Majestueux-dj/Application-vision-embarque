/*
 * partage.c - passage des images du thread capture au thread traitement
 *
 * 3 images qui tournent (triple buffering), on echange juste les pointeurs.
 * Voir le schema dans partage.h.
 */

#include "partage.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int partage_init(Partage *p)
{
    memset(p, 0, sizeof(*p));
    p->capture = &p->images[0];
    p->prete = &p->images[1];
    p->traitement = &p->images[2];

    pthread_mutex_init(&p->mutex, NULL);

    // par defaut pthread_cond_timedwait utilise CLOCK_REALTIME (l'heure systeme).
    // Sur la carte l'heure peut sauter (NTP, GPS...) et fausser le timeout,
    // donc on passe la condition sur CLOCK_MONOTONIC.
    pthread_condattr_t attr;
    pthread_condattr_init(&attr);
    pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
    pthread_cond_init(&p->cond, &attr);
    pthread_condattr_destroy(&attr);
    return 0;
}

void partage_detruire(Partage *p)
{
    for (int i = 0; i < 3; i++) {
        free(p->images[i].data);
        p->images[i].data = NULL;
    }
    pthread_cond_destroy(&p->cond);
    pthread_mutex_destroy(&p->mutex);
}

// thread capture : p->capture vient d'etre rempli
void partage_publier(Partage *p)
{
    pthread_mutex_lock(&p->mutex);

    // si "prete" n'a pas ete lue, elle va etre ecrasee -> perdue
    if (p->nouvelle)
        p->images_perdues++;

    Image *tmp = p->prete;
    p->prete = p->capture;
    p->capture = tmp;

    p->nouvelle = 1;
    p->images_publiees++;
    pthread_cond_signal(&p->cond);
    pthread_mutex_unlock(&p->mutex);
}

// thread traitement : attend une nouvelle image (avec timeout)
int partage_attendre(Partage *p, int timeout_ms)
{
    struct timespec limite;
    clock_gettime(CLOCK_MONOTONIC, &limite);
    limite.tv_sec += timeout_ms / 1000;
    limite.tv_nsec += (timeout_ms % 1000) * 1000000L;
    if (limite.tv_nsec >= 1000000000L) {
        limite.tv_sec += 1;
        limite.tv_nsec -= 1000000000L;
    }

    pthread_mutex_lock(&p->mutex);
    // while et pas if : la condition peut se reveiller sans qu'on ait
    // fait de signal (spurious wakeup), donc on reverifie
    while (!p->nouvelle && !p->arret) {
        if (pthread_cond_timedwait(&p->cond, &p->mutex, &limite) == ETIMEDOUT)
            break;
    }

    int ok = 0;
    if (p->nouvelle) {
        Image *tmp = p->traitement;
        p->traitement = p->prete;
        p->prete = tmp;
        p->nouvelle = 0;
        ok = 1;
    }
    pthread_mutex_unlock(&p->mutex);
    return ok;
}

// broadcast pour reveiller tout le monde
void partage_arreter(Partage *p)
{
    pthread_mutex_lock(&p->mutex);
    p->arret = 1;
    pthread_cond_broadcast(&p->cond);
    pthread_mutex_unlock(&p->mutex);
}

void partage_compteurs(Partage *p, unsigned long *publiees, unsigned long *perdues)
{
    pthread_mutex_lock(&p->mutex);
    *publiees = p->images_publiees;
    *perdues = p->images_perdues;
    pthread_mutex_unlock(&p->mutex);
}
