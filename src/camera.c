/*
 * camera.c - acquisition video avec V4L2
 *
 * Ordre des appels pour ouvrir la camera (fait une seule fois) :
 *   open, QUERYCAP, S_FMT, S_PARM, REQBUFS, mmap, QBUF, STREAMON
 * Ensuite pour chaque image :
 *   poll, DQBUF (on recupere un buffer rempli), copie, QBUF (on le rend)
 *
 * Teste avec la webcam integree du PC (HP True Vision FHD, driver uvcvideo).
 * Doc utilisee : https://www.kernel.org/doc/html/latest/userspace-api/media/v4l/capture.c.html
 */

#include "camera.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

double temps_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1000000.0;
}

// meme fonction que dans l'exemple du kernel : si un signal arrive pendant
// l'ioctl (Ctrl+C par ex) il renvoie EINTR, il faut juste recommencer
static int xioctl(int fd, unsigned long requete, void *arg)
{
    int r;
    do {
        r = ioctl(fd, requete, arg);
    } while (r == -1 && errno == EINTR);
    return r;
}

// le buffer de l'image est alloue une fois et reutilise ensuite.
// realloc seulement si l'image est plus grosse (arrive au 1er appel)
static int preparer_image(Image *img, size_t taille)
{
    if (img->taille_max < taille) {
        unsigned char *nouveau = realloc(img->data, taille);
        if (nouveau == NULL) {
            fprintf(stderr, "Erreur: plus de mémoire\n");
            return -1;
        }
        img->data = nouveau;
        img->taille_max = taille;
    }
    return 0;
}

static int essayer_format(Camera *cam, int largeur, int hauteur, unsigned int pixelformat)
{
    struct v4l2_format fmt;
    memset(&fmt, 0, sizeof(fmt));
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    fmt.fmt.pix.width = largeur;
    fmt.fmt.pix.height = hauteur;
    fmt.fmt.pix.pixelformat = pixelformat;
    fmt.fmt.pix.field = V4L2_FIELD_ANY;

    if (xioctl(cam->fd, VIDIOC_S_FMT, &fmt) < 0)
        return -1;

    // S_FMT ne renvoie pas d'erreur si le format n'est pas supporte,
    // le driver en met un autre a la place. Donc on verifie.
    if (fmt.fmt.pix.pixelformat != pixelformat)
        return -1;

    // pareil pour la taille, on garde ce que le driver a vraiment choisi
    cam->largeur = fmt.fmt.pix.width;
    cam->hauteur = fmt.fmt.pix.height;
    cam->octets_par_ligne = fmt.fmt.pix.bytesperline;
    // certains drivers mettent bytesperline a 0
    if (pixelformat == V4L2_PIX_FMT_YUYV && cam->octets_par_ligne < cam->largeur * 2)
        cam->octets_par_ligne = cam->largeur * 2;
    return 0;
}

int camera_ouvrir(Camera *cam, const char *device, int largeur, int hauteur, int fps)
{
    memset(cam, 0, sizeof(*cam));
    cam->fd = -1;

    // O_NONBLOCK : DQBUF ne bloque jamais, c'est poll() qui attend avec un timeout.
    // Comme ca si la camera ne repond plus on ne reste pas bloque.
    cam->fd = open(device, O_RDWR | O_NONBLOCK);
    if (cam->fd < 0) {
        fprintf(stderr, "Erreur: impossible d'ouvrir %s (%s)\n", device, strerror(errno));
        return -1;
    }

    // 1. c'est bien une camera ?
    struct v4l2_capability cap;
    memset(&cap, 0, sizeof(cap));
    if (xioctl(cam->fd, VIDIOC_QUERYCAP, &cap) < 0) {
        fprintf(stderr, "Erreur: %s n'est pas un périphérique V4L2\n", device);
        camera_fermer(cam);
        return -1;
    }
    // la webcam cree 2 noeuds (/dev/video0 et /dev/video1), le 2eme c'est
    // pour les metadonnees. device_caps donne les capacites du noeud ouvert.
    unsigned int caps = cap.capabilities;
    if (cap.capabilities & V4L2_CAP_DEVICE_CAPS)
        caps = cap.device_caps;
    if (!(caps & V4L2_CAP_VIDEO_CAPTURE) || !(caps & V4L2_CAP_STREAMING)) {
        fprintf(stderr, "Erreur: %s ne fait pas de capture vidéo en streaming "
                        "(essayer un autre /dev/videoX)\n", device);
        camera_fermer(cam);
        return -1;
    }
    printf("Caméra : %s (driver %s)\n", cap.card, cap.driver);

    // 2. format
    // YUYV en premier : pas compresse donc rien a decoder, et le gris c'est
    // directement le canal Y. MJPEG en secours si la webcam ne fait pas YUYV.
    if (essayer_format(cam, largeur, hauteur, V4L2_PIX_FMT_YUYV) == 0) {
        cam->format = FORMAT_YUYV;
    } else if (essayer_format(cam, largeur, hauteur, V4L2_PIX_FMT_MJPEG) == 0) {
        cam->format = FORMAT_MJPEG;
    } else {
        fprintf(stderr, "Erreur: la caméra ne supporte ni YUYV ni MJPEG\n");
        camera_fermer(cam);
        return -1;
    }
    if (cam->largeur != largeur || cam->hauteur != hauteur)
        printf("Info: la caméra a choisi %dx%d au lieu de %dx%d\n",
               cam->largeur, cam->hauteur, largeur, hauteur);

    // 3. fps
    // pas grave si ca ne marche pas. Remarque : meme avec 30 fps acceptes,
    // j'ai mesure 20 fps dans une piece sombre (l'exposition auto rallonge
    // le temps de pose). En pleine lumiere on est bien a 30.
    struct v4l2_streamparm parm;
    memset(&parm, 0, sizeof(parm));
    parm.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (xioctl(cam->fd, VIDIOC_G_PARM, &parm) == 0 &&
        (parm.parm.capture.capability & V4L2_CAP_TIMEPERFRAME)) {
        parm.parm.capture.timeperframe.numerator = 1;
        parm.parm.capture.timeperframe.denominator = fps;
        if (xioctl(cam->fd, VIDIOC_S_PARM, &parm) == 0)
            printf("Info: fps demandés %d, obtenus %u/%u\n", fps,
                   parm.parm.capture.timeperframe.denominator,
                   parm.parm.capture.timeperframe.numerator);
    }

    // 4. buffers
    // 4 buffers : assez pour que le driver ait toujours un buffer libre,
    // pas trop pour ne pas garder de vieilles images en attente.
    struct v4l2_requestbuffers req;
    memset(&req, 0, sizeof(req));
    req.count = NB_BUFFERS;
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    req.memory = V4L2_MEMORY_MMAP;
    if (xioctl(cam->fd, VIDIOC_REQBUFS, &req) < 0 || req.count < 2) {
        fprintf(stderr, "Erreur: REQBUFS a échoué (%s)\n", strerror(errno));
        camera_fermer(cam);
        return -1;
    }
    cam->nb_buffers = req.count;
    if (cam->nb_buffers > NB_BUFFERS)   // le driver peut en donner plus que demande
        cam->nb_buffers = NB_BUFFERS;

    // mmap : on voit directement la memoire du driver, pas de copie noyau -> appli
    for (int i = 0; i < cam->nb_buffers; i++) {
        struct v4l2_buffer buf;
        memset(&buf, 0, sizeof(buf));
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = i;
        if (xioctl(cam->fd, VIDIOC_QUERYBUF, &buf) < 0) {
            perror("QUERYBUF");
            camera_fermer(cam);
            return -1;
        }
        cam->tailles[i] = buf.length;
        cam->buffers[i] = mmap(NULL, buf.length, PROT_READ | PROT_WRITE, MAP_SHARED,
                               cam->fd, buf.m.offset);
        if (cam->buffers[i] == MAP_FAILED) {
            perror("mmap");
            cam->buffers[i] = NULL;
            camera_fermer(cam);
            return -1;
        }
    }

    // 5. on donne les buffers vides au driver et on demarre
    for (int i = 0; i < cam->nb_buffers; i++) {
        struct v4l2_buffer buf;
        memset(&buf, 0, sizeof(buf));
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = i;
        if (xioctl(cam->fd, VIDIOC_QBUF, &buf) < 0) {
            perror("QBUF");
            camera_fermer(cam);
            return -1;
        }
    }
    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (xioctl(cam->fd, VIDIOC_STREAMON, &type) < 0) {   // le voyant s'allume ici
        perror("STREAMON");
        camera_fermer(cam);
        return -1;
    }
    cam->streaming = 1;

    printf("Capture : %dx%d %s, %d buffers\n", cam->largeur, cam->hauteur,
           cam->format == FORMAT_YUYV ? "YUYV" : "MJPEG", cam->nb_buffers);
    return 0;
}

// Mode test : pas de camera, on fabrique les images.
// Utile pour tester sur une machine sans webcam (ou dans QEMU plus tard),
// et pour les tests auto car on sait exactement ou est l'objet qui bouge.
int camera_ouvrir_test(Camera *cam, int largeur, int hauteur, int fps)
{
    memset(cam, 0, sizeof(*cam));
    cam->fd = -1;
    cam->mode_test = 1;
    cam->largeur = largeur;
    cam->hauteur = hauteur;
    cam->octets_par_ligne = largeur * 2;
    cam->format = FORMAT_YUYV;
    cam->fps = fps;
    cam->prochaine_image_ms = temps_ms();
    printf("Capture : mire de test %dx%d @ %d fps\n", largeur, hauteur, fps);
    return 0;
}

// mire = degrade gris + carre blanc qui rebondit sur les bords
static int lire_mire(Camera *cam, Image *img)
{
    // on attend l'heure de la prochaine image pour respecter les fps
    double attente = cam->prochaine_image_ms - temps_ms();
    if (attente > 0)
        usleep((useconds_t)(attente * 1000));
    cam->prochaine_image_ms += 1000.0 / cam->fps;
    // si on est en retard on repart de maintenant (sinon rafale d'images)
    if (cam->prochaine_image_ms < temps_ms())
        cam->prochaine_image_ms = temps_ms();

    int w = cam->largeur;
    int h = cam->hauteur;
    if (preparer_image(img, (size_t)w * h * 2) < 0)
        return -1;

    // position du carre. le modulo sur 2*course + le "repli" ca fait un aller-retour.
    // (meme calcul dans tests/test_traitement.c, si on change ici il faut changer la-bas)
    int cote = h / 5;
    int course_x = w - cote;
    int course_y = h - cote;
    int px = (int)((cam->compteur * 7) % (2 * course_x));
    int py = (int)((cam->compteur * 5) % (2 * course_y));
    if (px > course_x) px = 2 * course_x - px;
    if (py > course_y) py = 2 * course_y - py;

    for (int y = 0; y < h; y++) {
        unsigned char *ligne = img->data + y * w * 2;
        for (int x = 0; x < w; x++) {
            int luminance = 16 + (x * 120) / w;
            if (x >= px && x < px + cote && y >= py && y < py + cote)
                luminance = 235;
            // YUYV : Y0 U Y1 V. un Y par pixel, U et V partages par 2 pixels.
            // 128 pour U et V = pas de couleur (gris)
            ligne[x * 2] = (unsigned char)luminance;
            ligne[x * 2 + 1] = 128;
        }
    }

    img->taille = (size_t)w * h * 2;
    img->largeur = w;
    img->hauteur = h;
    img->octets_par_ligne = w * 2;
    img->format = FORMAT_YUYV;
    img->temps_capture_ms = temps_ms();
    cam->compteur++;
    return 0;
}

int camera_lire(Camera *cam, Image *img, int timeout_ms)
{
    if (cam->mode_test)
        return lire_mire(cam, img);

    struct pollfd pfd;
    pfd.fd = cam->fd;
    pfd.events = POLLIN;
    pfd.revents = 0;
    int r = poll(&pfd, 1, timeout_ms);
    if (r < 0) {
        if (errno == EINTR)
            return 1;
        perror("poll");
        return -1;
    }
    if (r == 0)
        return 1;   // timeout
    if (pfd.revents & (POLLERR | POLLHUP)) {
        fprintf(stderr, "Erreur: la caméra ne répond plus (débranchée ?)\n");
        return -1;
    }

    struct v4l2_buffer buf;
    memset(&buf, 0, sizeof(buf));
    buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    buf.memory = V4L2_MEMORY_MMAP;
    if (xioctl(cam->fd, VIDIOC_DQBUF, &buf) < 0) {
        if (errno == EAGAIN)
            return 1;
        perror("DQBUF");
        return -1;
    }
    double t = temps_ms();   // heure de capture, sert pour la latence

    int resultat = 1;
    if (!(buf.flags & V4L2_BUF_FLAG_ERROR) && buf.bytesused > 0 && (int)buf.index < cam->nb_buffers) {
        // Important : on copie et on rend le buffer TOUT DE SUITE.
        // Si on le garde pendant le traitement, le driver n'a plus de
        // buffer libre et il perd des images.
        // La copie de 600 Ko prend quelques dizaines de µs, ca va.
        // TODO: essayer DMABUF pour eviter la copie
        if (preparer_image(img, buf.bytesused) == 0) {
            memcpy(img->data, cam->buffers[buf.index], buf.bytesused);
            img->taille = buf.bytesused;
            img->largeur = cam->largeur;
            img->hauteur = cam->hauteur;
            img->octets_par_ligne = cam->octets_par_ligne;
            img->format = cam->format;
            img->temps_capture_ms = t;
            resultat = 0;
        } else {
            resultat = -1;
        }
    }

    // on rend le buffer au driver (meme si l'image etait abimee)
    if (xioctl(cam->fd, VIDIOC_QBUF, &buf) < 0) {
        perror("QBUF");
        return -1;
    }

    // image YUYV incomplete -> on la jette
    if (resultat == 0 && cam->format == FORMAT_YUYV &&
        img->taille < (size_t)cam->octets_par_ligne * cam->hauteur)
        resultat = 1;

    return resultat;
}

// Marche aussi si camera_ouvrir a echoue au milieu (c'est pour ca
// qu'on teste chaque champ avant de liberer).
void camera_fermer(Camera *cam)
{
    if (cam->streaming) {
        enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        xioctl(cam->fd, VIDIOC_STREAMOFF, &type);
        cam->streaming = 0;
    }
    for (int i = 0; i < cam->nb_buffers; i++) {
        if (cam->buffers[i] != NULL)
            munmap(cam->buffers[i], cam->tailles[i]);
        cam->buffers[i] = NULL;
    }
    cam->nb_buffers = 0;
    if (cam->fd >= 0)
        close(cam->fd);
    cam->fd = -1;
}
