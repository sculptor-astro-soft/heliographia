/* Heliographia — lectura de los cuadros de una sesión y miniaturas.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 *
 * FITS y BMP con el lector de Photometria; PNG, JPG y TIFF con GdkPixbuf
 * (8 bits). Todo se pasa a un solo plano de luminancia en float y con la
 * fila 0 abajo (convención FITS), así todos los cuadros usan las mismas
 * coordenadas: x a la derecha, y hacia arriba.
 */
#ifndef HG_FRAMEIMG_H
#define HG_FRAMEIMG_H

#include <gdk-pixbuf/gdk-pixbuf.h>
#include "../core/image.h"

typedef struct {
    int    w, h;
    double jd;         /* mitad de la exposición (UT), 0 si no se sabe */
    double focal_mm;   /* FOCALLEN, 0 si no hay */
    double pixel_um;   /* XPIXSZ (con binning), 0 si no hay */
} HgFrameInfo;

int  hg_frame_load(const char *path, PmImage **img, HgFrameInfo *info, char *err, size_t errlen);

/* Miniatura de lado máximo size, estirada entre los percentiles 0.5 y 99.9. */
GdkPixbuf *hg_frame_thumb(const PmImage *img, int size);

/* Miniatura guardada en la carpeta de la observación (cache/), o NULL. */
GdkPixbuf *hg_frame_thumb_cached(const char *obsdir, const char *path, int size);
void       hg_frame_thumb_store(const char *obsdir, const char *path, GdkPixbuf *pb);

/* Para pg_video_set_loader (secuencias de PNG, TIFF o JPG que apila el motor de Planetographia):
 * como allá, la fila 0 ARRIBA y gris en un plano o color en tres. Se registra con hg_frame_init(). */
int  hg_seq_loader(const char *path, PmImage **out, char *msg, size_t msglen);
void hg_frame_init(void);

#endif
