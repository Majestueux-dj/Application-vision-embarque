// Test du partage d'images entre deux threads.
// On vérifie :
//   - que les numéros reçus sont toujours croissants (pas de vieille image)
//   - que chaque image publiée est soit traitée soit comptée comme perdue

#include <stdio.h>
#include <unistd.h>

#include "partage.h"

#define NB_IMAGES 5000

static Partage partage;

static void *producteur(void *arg)
{
    (void)arg;
    for (unsigned long i = 0; i < NB_IMAGES; i++) {
        partage.capture->numero = i;
        partage_publier(&partage);
        if (i % 100 == 0)
            usleep(100);   // un peu d'irrégularité comme une vraie caméra
    }
    partage_arreter(&partage);
    return NULL;
}

int main(void)
{
    partage_init(&partage);

    pthread_t t;
    pthread_create(&t, NULL, producteur, NULL);

    unsigned long lues = 0;
    long dernier = -1;
    int erreur = 0;

    while (1) {
        if (!partage_attendre(&partage, 1000)) {
            if (partage.arret)
                break;
            continue;
        }
        long n = (long)partage.traitement->numero;
        if (n <= dernier) {
            printf("ERREUR : image %ld reçue après %ld\n", n, dernier);
            erreur = 1;
        }
        dernier = n;
        lues++;
        if (lues % 7 == 0)
            usleep(50);    // consommateur un peu lent -> il doit y avoir des pertes
    }
    pthread_join(t, NULL);

    unsigned long publiees, perdues;
    partage_compteurs(&partage, &publiees, &perdues);
    printf("publiées %lu, lues %lu, perdues %lu\n", publiees, lues, perdues);

    if (publiees != NB_IMAGES) {
        printf("ERREUR : nombre d'images publiées\n");
        erreur = 1;
    }
    if (lues + perdues != publiees) {
        printf("ERREUR : lues + perdues != publiées\n");
        erreur = 1;
    }
    if (dernier != NB_IMAGES - 1) {
        printf("ERREUR : la dernière image n'a pas été lue\n");
        erreur = 1;
    }

    partage_detruire(&partage);
    printf(erreur ? "ECHEC\n" : "OK\n");
    return erreur;
}
