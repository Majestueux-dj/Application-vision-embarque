/*
 * traitement.cpp - partie OpenCV (seul fichier C++ du projet)
 *
 * Detection de mouvement par soustraction de fond :
 *   gris -> reduction -> flou -> difference avec le fond -> seuil
 *   -> dilatation -> contours -> rectangles
 * Le fond est une moyenne glissante des images precedentes.
 *
 * Limite vue en test avec la mire : un objet rapide laisse une "trainee",
 * son ancienne position reste un moment dans le fond et le rectangle est
 * plus grand que l'objet. A essayer : createBackgroundSubtractorMOG2.
 * Autre limite : ca suppose une camera fixe.
 */

#include "traitement.h"

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#ifdef AVEC_AFFICHAGE
#include <opencv2/highgui.hpp>
#endif

#include <stdio.h>
#include <string.h>
#include <vector>

// variables globales du module : ok tant qu'on a une seule camera.
// Les Mat sont gardees d'une image a l'autre, OpenCV reutilise leur
// memoire, donc pas d'allocation a chaque image.
static ParamsTraitement params;
static cv::Mat gris, couleur, petite, floue;
static cv::Mat fond, fond_8bits, difference, masque, contours, contours_grands;
static cv::Mat image_dessinee;
static int image_dessinee_ok = 0;
static long nb_images = 0;

static const int IMAGES_APPRENTISSAGE = 15;   // ~0.5 s a 30 fps, ne pas bouger au demarrage
static const double VITESSE_FOND = 0.05;      // 5% de la nouvelle image a chaque fois

int traitement_init(ParamsTraitement p)
{
    params = p;
    nb_images = 0;
    fond.release();
    image_dessinee_ok = 0;
    // on a deja nos 2 threads, pas la peine qu'OpenCV en rajoute
    // (sur une petite carte ca rend les temps moins reguliers)
    cv::setNumThreads(1);
    return 0;
}

static int convertir(const Image *img, int avec_couleur)
{
    if (img->format == FORMAT_YUYV) {
        // pas de copie, la Mat pointe sur nos donnees. Attention a bien
        // passer octets_par_ligne sinon l'image est decalee.
        cv::Mat yuyv(img->hauteur, img->largeur, CV_8UC2, img->data, img->octets_par_ligne);
        cv::cvtColor(yuyv, gris, cv::COLOR_YUV2GRAY_YUYV);
        if (avec_couleur)
            cv::cvtColor(yuyv, couleur, cv::COLOR_YUV2BGR_YUYV);
        return 0;
    }
    if (img->format == FORMAT_MJPEG) {
        cv::Mat jpeg(1, (int)img->taille, CV_8UC1, img->data);
        if (avec_couleur) {
            couleur = cv::imdecode(jpeg, cv::IMREAD_COLOR);
            if (couleur.empty())
                return -1;
            cv::cvtColor(couleur, gris, cv::COLOR_BGR2GRAY);
        } else {
            gris = cv::imdecode(jpeg, cv::IMREAD_GRAYSCALE);
        }
        if (gris.empty())   // trame jpeg corrompue, ca arrive en USB
            return -1;
        return 0;
    }
    return -1;
}

static void detecter_mouvement(double echelle, Resultat *res)
{
    // 1ere image : elle devient le fond
    if (fond.empty() || fond.size() != floue.size()) {
        floue.convertTo(fond, CV_32F);   // float obligatoire pour accumulateWeighted
        nb_images = 0;
        return;
    }

    fond.convertTo(fond_8bits, CV_8U);
    cv::absdiff(floue, fond_8bits, difference);
    cv::threshold(difference, masque, params.seuil, 255, cv::THRESH_BINARY);
    cv::dilate(masque, masque, cv::Mat(), cv::Point(-1, -1), 2);  // recolle les morceaux

    // fond = 95% ancien fond + 5% image actuelle
    cv::accumulateWeighted(floue, fond, VITESSE_FOND);

    if (nb_images < IMAGES_APPRENTISSAGE)
        return;

    res->activite = (double)cv::countNonZero(masque) / (double)masque.total();

    std::vector<std::vector<cv::Point>> liste;
    cv::findContours(masque, liste, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);

    // aire_min est en pleine resolution, l'image est reduite -> on adapte
    double aire_min = params.aire_min * echelle * echelle;
    for (size_t i = 0; i < liste.size() && res->nb_objets < MAX_OBJETS; i++) {
        if (cv::contourArea(liste[i]) < aire_min)
            continue;
        cv::Rect r = cv::boundingRect(liste[i]);
        Rectangle *o = &res->objets[res->nb_objets];
        o->x = (int)(r.x / echelle);
        o->y = (int)(r.y / echelle);
        o->largeur = (int)(r.width / echelle);
        o->hauteur = (int)(r.height / echelle);
        res->nb_objets++;
    }
}

static void dessiner_resultat(const Resultat *res, const char *texte)
{
    if (couleur.empty())
        cv::cvtColor(gris, couleur, cv::COLOR_GRAY2BGR);

    if (params.mode == MODE_CONTOURS && !contours.empty()) {
        cv::resize(contours, contours_grands, couleur.size(), 0, 0, cv::INTER_NEAREST);
        couleur.setTo(cv::Scalar(0, 255, 0), contours_grands);
    }

    // rouge = (0,0,255) car OpenCV est en BGR
    for (int i = 0; i < res->nb_objets; i++) {
        const Rectangle *o = &res->objets[i];
        cv::rectangle(couleur, cv::Rect(o->x, o->y, o->largeur, o->hauteur),
                      cv::Scalar(0, 0, 255), 2);
    }

    if (texte != NULL && texte[0] != '\0') {
        // noir epais puis blanc fin par-dessus, lisible sur fond clair ou fonce
        cv::putText(couleur, texte, cv::Point(8, 22), cv::FONT_HERSHEY_SIMPLEX, 0.55,
                    cv::Scalar(0, 0, 0), 3, cv::LINE_AA);
        cv::putText(couleur, texte, cv::Point(8, 22), cv::FONT_HERSHEY_SIMPLEX, 0.55,
                    cv::Scalar(255, 255, 255), 1, cv::LINE_AA);
    }

    image_dessinee = couleur;
    image_dessinee_ok = 1;
}

int traitement_image(const Image *img, int dessiner, const char *texte, Resultat *res)
{
    memset(res, 0, sizeof(*res));
    int64_t debut = cv::getTickCount();

    // une exception C++ qui remonte dans du C = crash. Donc tout dans un try.
    try {
        couleur.release();
        if (convertir(img, dessiner) != 0) {
            fprintf(stderr, "Attention: image %lu illisible\n", img->numero);
            return -1;
        }

        if (params.mode != MODE_AUCUN) {
            // 640 -> 320 de large = 4x moins de pixels. Sur PC ca change peu,
            // sur une carte ARM ca fait la difference.
            double echelle = 1.0;
            if (gris.cols > params.largeur_travail) {
                echelle = (double)params.largeur_travail / gris.cols;
                cv::resize(gris, petite, cv::Size(), echelle, echelle, cv::INTER_AREA);
            } else {
                petite = gris;
            }
            // flou pour enlever le bruit du capteur, sinon des pixels qui
            // scintillent sont vus comme du mouvement
            cv::GaussianBlur(petite, floue, cv::Size(5, 5), 0);

            if (params.mode == MODE_MOUVEMENT) {
                detecter_mouvement(echelle, res);
            } else {
                cv::Canny(floue, contours, params.seuil, params.seuil * 3);
                res->activite = (double)cv::countNonZero(contours) / (double)contours.total();
            }
        }
        nb_images++;

        // image couleur + dessin seulement si besoin, c'est ce qui coute le plus
        if (dessiner)
            dessiner_resultat(res, texte);
    } catch (const cv::Exception &e) {
        fprintf(stderr, "Erreur OpenCV: %s\n", e.what());
        return -1;
    } catch (...) {
        fprintf(stderr, "Erreur inconnue dans le traitement\n");
        return -1;
    }

    res->duree_ms = (cv::getTickCount() - debut) * 1000.0 / cv::getTickFrequency();
    return 0;
}

int traitement_sauver(const char *chemin)
{
    if (!image_dessinee_ok)
        return -1;
    try {
        std::vector<int> qualite = {cv::IMWRITE_JPEG_QUALITY, 85};
        if (cv::imwrite(chemin, image_dessinee, qualite))
            return 0;
    } catch (const cv::Exception &e) {
        fprintf(stderr, "Erreur imwrite: %s\n", e.what());
    }
    return -1;
}

int traitement_affichage_dispo(void)
{
#ifdef AVEC_AFFICHAGE
    return 1;
#else
    return 0;
#endif
}

int traitement_afficher(void)
{
#ifdef AVEC_AFFICHAGE
    if (!image_dessinee_ok)
        return -1;
    try {
        cv::imshow("vision-app", image_dessinee);
        return cv::waitKey(1);   // sans waitKey la fenetre ne se met pas a jour
    } catch (const cv::Exception &e) {
        fprintf(stderr, "Erreur affichage: %s\n", e.what());
    }
#endif
    return -1;
}

void traitement_fin(void)
{
#ifdef AVEC_AFFICHAGE
    if (image_dessinee_ok)
        cv::destroyAllWindows();
#endif
    gris.release();
    couleur.release();
    fond.release();
    image_dessinee.release();
    image_dessinee_ok = 0;
}
