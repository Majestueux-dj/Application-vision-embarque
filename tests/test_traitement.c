// Test de la détection de mouvement avec la mire (carré blanc qui bouge).
// Après l'apprentissage du fond on doit détecter au moins un objet,
// et le rectangle doit avoir à peu près la taille du carré.

#include <stdio.h>
#include <stdlib.h>

#include "camera.h"
#include "traitement.h"

int main(void)
{
    Camera cam;
    Image img = {0};
    int erreur = 0;

    camera_ouvrir_test(&cam, 640, 480, 1000);

    ParamsTraitement p;
    p.mode = MODE_MOUVEMENT;
    p.seuil = 25;
    p.aire_min = 500;
    p.largeur_travail = 320;
    traitement_init(p);

    int images_avec_objet = 0;
    int position_ok = 0;
    for (int i = 0; i < 60; i++) {
        if (camera_lire(&cam, &img, 100) != 0) {
            printf("ERREUR : lecture mire\n");
            erreur = 1;
            break;
        }
        img.numero = i;

        Resultat res;
        if (traitement_image(&img, 0, NULL, &res) != 0) {
            printf("ERREUR : traitement image %d\n", i);
            erreur = 1;
            break;
        }
        if (res.nb_objets > 0) {
            images_avec_objet++;
            // position du carré dans la mire (même calcul que dans camera.c)
            // carré de 480/5 = 96 pixels, course = taille image - carré
            int px = (i * 7) % (2 * 544);
            int py = (i * 5) % (2 * 384);
            if (px > 544) px = 2 * 544 - px;
            if (py > 384) py = 2 * 384 - py;
            int cx = px + 48, cy = py + 48;   // centre du carré
            // le rectangle est plus grand que le carré à cause de la "traînée"
            // (le fond garde un peu l'ancienne position), mais il doit contenir le centre
            Rectangle *o = &res.objets[0];
            if (cx >= o->x && cx <= o->x + o->largeur && cy >= o->y && cy <= o->y + o->hauteur)
                position_ok++;
        }
    }

    printf("images avec objet : %d / 60, position correcte : %d\n", images_avec_objet, position_ok);
    // 15 images d'apprentissage, donc on doit en avoir au moins 40 avec un objet
    if (images_avec_objet < 40 || position_ok < 40) {
        printf("ERREUR : détection insuffisante\n");
        erreur = 1;
    }

    // mode contours : il doit y avoir des contours (le bord du carré)
    p.mode = MODE_CONTOURS;
    p.seuil = 50;
    traitement_init(p);
    Resultat res;
    camera_lire(&cam, &img, 100);
    traitement_image(&img, 1, "test", &res);
    printf("contours : activité %.3f\n", res.activite);
    if (res.activite <= 0.0) {
        printf("ERREUR : pas de contours trouvés\n");
        erreur = 1;
    }

    traitement_fin();
    free(img.data);
    camera_fermer(&cam);
    printf(erreur ? "ECHEC\n" : "OK\n");
    return erreur;
}
