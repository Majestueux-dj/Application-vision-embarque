/*
 * vision-app - acquisition video temps reel (V4L2) + traitement OpenCV
 * Systeme de vision embarque sur Linux / Yocto
 *
 * 2 threads :
 *   - thread capture   : lit la webcam en continu et publie les images (partage.c)
 *   - thread principal : prend la derniere image, la traite, sauvegarde/affiche,
 *                        et calcule les stats
 * Le traitement est dans le thread principal parce qu'imshow d'OpenCV
 * doit etre appele depuis le thread principal.
 */

#include <errno.h>
#include <getopt.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "camera.h"
#include "partage.h"
#include "traitement.h"

#define VERSION "0.1"

// Ctrl+C ou systemctl stop (SIGTERM) -> arreter = 1
static volatile sig_atomic_t arreter = 0;

static void gestion_signal(int sig)
{
    (void)sig;
    // dans un handler de signal on ne fait presque rien (pas de printf,
    // pas de malloc), juste lever le drapeau. La boucle s'arrete toute seule.
    arreter = 1;
}

// options (valeurs par defaut)
static const char *device = "/dev/video0";
static int mode_test = 0;
static int largeur = 640;
static int hauteur = 480;
static int fps = 30;
static int mode = MODE_MOUVEMENT;
static int seuil = 25;
static int aire_min = 500;
static const char *dossier = NULL;   // NULL = pas de sauvegarde
static int intervalle_sauvegarde_ms = 1000;
static int afficher = 0;
static long nb_images_max = 0;       // 0 = pas de limite
static int periode_stats = 2;

static Camera camera;
static Partage partage;

static void aide(const char *nom)
{
    printf("vision-app %s - acquisition vidéo et traitement d'image\n\n", VERSION);
    printf("Utilisation : %s [options]\n\n", nom);
    printf("  -d DEVICE   périphérique vidéo (défaut /dev/video0)\n");
    printf("  -t          mode test : mire générée, pas besoin de caméra\n");
    printf("  -W LARGEUR  largeur demandée (défaut 640)\n");
    printf("  -H HAUTEUR  hauteur demandée (défaut 480)\n");
    printf("  -f FPS      images par seconde (défaut 30)\n");
    printf("  -m MODE     mouvement | contours | aucun (défaut mouvement)\n");
    printf("  -s SEUIL    seuil de détection (défaut 25)\n");
    printf("  -a AIRE     aire mini d'un objet en pixels (défaut 500)\n");
    printf("  -o DOSSIER  sauvegarde des images JPEG annotées dans DOSSIER\n");
    printf("  -i MS       intervalle mini entre deux sauvegardes (défaut 1000)\n");
    printf("  -D          afficher la vidéo dans une fenêtre (PC seulement)\n");
    printf("  -n N        s'arrêter après N images traitées\n");
    printf("  -p SEC      période d'affichage des statistiques (défaut 2)\n");
    printf("  -h          cette aide\n\n");
    printf("Exemples :\n");
    printf("  %s -D                       webcam + fenêtre (q pour quitter)\n", nom);
    printf("  %s -t -n 300                test sans caméra\n", nom);
    printf("  %s -o /var/lib/vision       sur la cible, sauvegarde quand ça bouge\n", nom);
}

static int lire_options(int argc, char **argv)
{
    int opt;
    while ((opt = getopt(argc, argv, "d:tW:H:f:m:s:a:o:i:Dn:p:h")) != -1) {
        switch (opt) {
        case 'd': device = optarg; break;
        case 't': mode_test = 1; break;
        case 'W': largeur = atoi(optarg); break;
        case 'H': hauteur = atoi(optarg); break;
        case 'f': fps = atoi(optarg); break;
        case 'm':
            if (strcmp(optarg, "mouvement") == 0) mode = MODE_MOUVEMENT;
            else if (strcmp(optarg, "contours") == 0) mode = MODE_CONTOURS;
            else if (strcmp(optarg, "aucun") == 0) mode = MODE_AUCUN;
            else {
                fprintf(stderr, "Mode inconnu : %s\n", optarg);
                return -1;
            }
            break;
        case 's': seuil = atoi(optarg); break;
        case 'a': aire_min = atoi(optarg); break;
        case 'o': dossier = optarg; break;
        case 'i': intervalle_sauvegarde_ms = atoi(optarg); break;
        case 'D': afficher = 1; break;
        case 'n': nb_images_max = atol(optarg); break;
        case 'p': periode_stats = atoi(optarg); break;
        case 'h': aide(argv[0]); exit(0);
        default:  aide(argv[0]); return -1;
        }
    }

    // atoi renvoie 0 si ce n'est pas un nombre, les tests ci-dessous l'attrapent
    if (largeur < 16 || largeur > 4096 || hauteur < 16 || hauteur > 4096) {
        fprintf(stderr, "Taille d'image invalide\n");
        return -1;
    }
    if (fps < 1 || fps > 1000) {
        fprintf(stderr, "fps invalide (1 à 1000)\n");
        return -1;
    }
    if (seuil < 1 || seuil > 255) {
        fprintf(stderr, "seuil invalide (1 à 255)\n");
        return -1;
    }
    if (periode_stats < 1)
        periode_stats = 1;
    if (afficher && !traitement_affichage_dispo()) {
        printf("Attention: compilé sans affichage, option -D ignorée\n");
        afficher = 0;
    }
    return 0;
}

static void *thread_capture(void *arg)
{
    (void)arg;
    unsigned long numero = 0;
    int erreurs_de_suite = 0;

    while (!arreter) {
        int r = camera_lire(&camera, partage.capture, 200);
        if (r == 0) {
            partage.capture->numero = numero++;
            partage_publier(&partage);
            erreurs_de_suite = 0;
        } else if (r < 0) {
            // une erreur isolee ca peut arriver, 10 de suite = camera perdue
            // (debranchee...). On arrete, systemd relancera le programme.
            erreurs_de_suite++;
            if (erreurs_de_suite > 10) {
                fprintf(stderr, "Erreur: trop d'erreurs caméra, arrêt\n");
                arreter = 1;
            }
            usleep(10000);
        }
        // r == 1 : timeout, on reboucle
    }

    partage_arreter(&partage);   // debloque le thread principal s'il attend
    return NULL;
}

int main(int argc, char **argv)
{
    // Sous systemd, stdout n'est pas un terminal donc printf garde tout en
    // memoire et les logs arrivent par paquets dans journalctl.
    // _IOLBF = on vide a chaque fin de ligne.
    setvbuf(stdout, NULL, _IOLBF, 0);

    if (lire_options(argc, argv) != 0)
        return 1;

    // Bug rencontre : lance depuis le terminal de VS Code (installe en snap),
    // l'option -D plantait :
    //   "GLib-GIO-ERROR ... no key named 'antialiasing'"
    //   puis "symbol lookup error ... /snap/core20/.../libpthread.so.0"
    // Le snap ajoute des variables (GTK_PATH, GSETTINGS_SCHEMA_DIR...) qui
    // pointent vers ses propres fichiers GTK. La fenetre OpenCV passe par Qt5
    // qui charge le theme GTK3... avec les mauvais fichiers. Trouve en
    // regardant /proc/<pid>/environ. On enleve ces variables avant d'ouvrir
    // la fenetre. Depuis un terminal normal le probleme n'existe pas.
    if (afficher) {
        const char *gtk_path = getenv("GTK_PATH");
        if (gtk_path != NULL && strstr(gtk_path, "/snap/") != NULL) {
            printf("Info: terminal lancé depuis un snap (VS Code ?), "
                   "on nettoie les variables GTK pour l'affichage\n");
            unsetenv("GTK_PATH");
            unsetenv("GTK_EXE_PREFIX");
            unsetenv("GIO_MODULE_DIR");
            unsetenv("GSETTINGS_SCHEMA_DIR");
        }
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = gestion_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    int ret;
    if (mode_test)
        ret = camera_ouvrir_test(&camera, largeur, hauteur, fps);
    else
        ret = camera_ouvrir(&camera, device, largeur, hauteur, fps);
    if (ret != 0)
        return 1;

    if (dossier != NULL) {
        if (mkdir(dossier, 0755) != 0 && errno != EEXIST) {
            fprintf(stderr, "Erreur: impossible de créer %s (%s)\n", dossier, strerror(errno));
            camera_fermer(&camera);
            return 1;
        }
    }

    ParamsTraitement params;
    params.mode = mode;
    params.seuil = seuil;
    params.aire_min = aire_min;
    params.largeur_travail = 320;
    traitement_init(params);

    partage_init(&partage);

    pthread_t thread;
    if (pthread_create(&thread, NULL, thread_capture, NULL) != 0) {
        fprintf(stderr, "Erreur: pthread_create\n");
        partage_detruire(&partage);
        camera_fermer(&camera);
        return 1;
    }

    printf("Démarrage (mode %s). Ctrl+C pour arrêter.\n",
           mode == MODE_MOUVEMENT ? "mouvement" : mode == MODE_CONTOURS ? "contours" : "aucun");

    // stats
    unsigned long nb_traitees = 0;
    unsigned long nb_erreurs = 0;
    unsigned long nb_sauvegardes = 0;
    double debut = temps_ms();
    double debut_periode = debut;
    unsigned long traitees_periode = 0;
    unsigned long publiees_avant = 0;
    unsigned long perdues_avant = 0;
    double somme_latence = 0, latence_max = 0, somme_duree = 0;
    double fps_mesure = 0;
    double derniere_sauvegarde = 0;
    int objets_periode = 0;

    while (!arreter) {
        if (!partage_attendre(&partage, 500)) {
            if (partage.arret)
                break;
            continue;
        }
        Image *img = partage.traitement;

        double maintenant = temps_ms();
        int peut_sauver = dossier != NULL &&
                          (maintenant - derniere_sauvegarde) >= intervalle_sauvegarde_ms;
        int dessiner = afficher || peut_sauver;

        char texte[128];
        snprintf(texte, sizeof(texte), "#%lu  %.1f fps", img->numero, fps_mesure);

        Resultat res;
        if (traitement_image(img, dessiner, texte, &res) != 0) {
            nb_erreurs++;
            continue;
        }

        // latence = de la sortie du driver (DQBUF) a la fin du traitement
        double latence = temps_ms() - img->temps_capture_ms;
        somme_latence += latence;
        if (latence > latence_max)
            latence_max = latence;
        somme_duree += res.duree_ms;
        if (res.nb_objets > objets_periode)
            objets_periode = res.nb_objets;
        nb_traitees++;
        traitees_periode++;

        // en mode mouvement on ne sauve que s'il y a quelque chose, et pas plus
        // d'une image par intervalle -> on ne remplit pas la carte SD
        if (peut_sauver && (mode != MODE_MOUVEMENT || res.nb_objets > 0)) {
            char chemin[512];
            snprintf(chemin, sizeof(chemin), "%s/image_%06lu.jpg", dossier, img->numero);
            if (traitement_sauver(chemin) == 0) {
                nb_sauvegardes++;
                printf("Sauvegarde %s (%d objet(s))\n", chemin, res.nb_objets);
            }
            derniere_sauvegarde = maintenant;
        }

        if (afficher) {
            int touche = traitement_afficher();
            if (touche == 'q' || touche == 27)   // 27 = Echap
                arreter = 1;
        }

        // la latence max est aussi importante que la moyenne (temps reel)
        double duree_periode = (temps_ms() - debut_periode) / 1000.0;
        if (duree_periode >= periode_stats) {
            unsigned long publiees, perdues;
            partage_compteurs(&partage, &publiees, &perdues);
            double fps_capture = (publiees - publiees_avant) / duree_periode;
            fps_mesure = traitees_periode / duree_periode;
            printf("[stats] capture %.1f fps | traitement %.1f fps | perdues %lu | "
                   "latence moy %.1f ms max %.1f ms | traitement %.2f ms | objets %d\n",
                   fps_capture, fps_mesure, perdues - perdues_avant,
                   somme_latence / traitees_periode, latence_max,
                   somme_duree / traitees_periode, objets_periode);

            publiees_avant = publiees;
            perdues_avant = perdues;
            debut_periode = temps_ms();
            traitees_periode = 0;
            somme_latence = 0;
            latence_max = 0;
            somme_duree = 0;
            objets_periode = 0;
        }

        if (nb_images_max > 0 && (long)nb_traitees >= nb_images_max)
            arreter = 1;
    }

    // ordre important : d'abord attendre la fin du thread capture,
    // ensuite seulement liberer la memoire et fermer la camera
    arreter = 1;
    pthread_join(thread, NULL);

    unsigned long publiees, perdues;
    partage_compteurs(&partage, &publiees, &perdues);
    double total = (temps_ms() - debut) / 1000.0;
    printf("Fin : %lu images capturées, %lu traitées, %lu perdues, %lu erreurs, "
           "%lu sauvegardes en %.1f s\n",
           publiees, nb_traitees, perdues, nb_erreurs, nb_sauvegardes, total);

    traitement_fin();
    partage_detruire(&partage);
    camera_fermer(&camera);

    // 0 image traitee = probleme (utilise par le test ctest et par systemd)
    return nb_traitees > 0 ? 0 : 1;
}
