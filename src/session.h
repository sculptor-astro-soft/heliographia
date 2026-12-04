/* Heliographia — operaciones sobre una observación que comparten la ventana
 * y la línea de comandos: importar cuadros, buscar el limbo, dibujar el disco.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#ifndef HG_SESSION_H
#define HG_SESSION_H

#include <cairo.h>
#include "../core/limb.h"
#include "../core/obs.h"
#include "../core/solarstack.h"

#define HG_THUMB 96          /* miniatura de la ficha */
#define HG_FRAME_THUMB 72    /* miniatura de cada cuadro */

/* Radio del disco en píxeles para ubicar cuadros: el de la efeméride y la
 * escala del instrumento, o el del mejor ajuste con radio libre; 0 si no
 * hay ninguno. */
double hg_ref_radius(const HgObs *o);

/* Busca el limbo en el cuadro idx (img ya cargada). fixed: usar el radio de
 * referencia si lo hay. Devuelve 1 y ubica el cuadro si lo encontró. */
int hg_place_by_limb(HgObs *o, int idx, const PmImage *img, int fixed, HgLimbFit *fit);

/* Importa un archivo: lo lee, controla que sea del instrumento, busca el
 * limbo y guarda la miniatura. Índice del cuadro o −1 (motivo en err). */
int hg_import_file(HgObs *o, const char *path, int fixed, HgLimbFit *fit, char *err, size_t errlen);

/* Apila un video (SER, AVI o una imagen de una secuencia) con el motor de Planetographia, guarda el
 * apilado, su ruido y la versión realzada en stacks/ de la observación, y lo agrega como un cuadro
 * más (control del sensor con el tamaño del video), con el limbo buscado sobre el apilado sin
 * realzar. Índice del cuadro o −1 (motivo en err; también si se canceló). */
int hg_import_video(HgObs *o, const char *video, const HgStackOpts *opts, int fixed, HgLimbFit *fit,
                    HgStackInfo *info, PgProgress cb, void *cbd, char *err, size_t errlen);

/* Cuadro → disco: (x, y) en píxeles de memoria del cuadro → (u, v) en radios. */
int hg_frame_to_disk(const HgObs *o, int idx, double x, double y, double *u, double *v);
void hg_disk_to_frame(const HgObs *o, int idx, double u, double v, double *x, double *y);

typedef struct {
    int    footprints;     /* contornos de los cuadros */
    int    current_frame;  /* resaltado, −1 ninguno */
    int    active_group;   /* resaltado, 0 ninguno */
    int    selected_spot;
    int    labels;         /* números de los grupos */
    int    paper;          /* fondo de papel (ficha y lámina) */
} HgDiskStyle;

/* Dibuja el disco reconstruido, centro (x, y) y radio rad en el cairo. */
void hg_draw_disk(cairo_t *cr, double x, double y, double rad, const HgObs *o, const HgDiskStyle *st);

/* Guarda thumb.png y disk.png en la carpeta de la observación. */
void hg_write_disk_images(const HgObs *o);

/* Guarda la observación e imágenes; 0 o −1 con mensaje. */
int hg_save(HgObs *o, char *err, size_t errlen);

#endif
