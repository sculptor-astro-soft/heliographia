/* Planetographia — calidad de cada cuadro, alineado y apilado.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 *
 * Dos pasadas sobre el video, sin cargarlo entero:
 *   1. pg_analyze: cada cuadro se lee, se ubica el planeta (centroide del brillo sobre un umbral),
 *      se recorta una ventana alrededor y se mide su nitidez. Solo quedan números por cuadro.
 *   2. pg_stack: se elige el cuadro (o el promedio) de referencia, y los cuadros elegidos se leen
 *      otra vez, se alinean contra la referencia y se suman en un acumulador, pesados por calidad.
 *
 * Coordenadas: x hacia la derecha, y hacia abajo, como en el video (fila 0 arriba).
 */
#ifndef PG_STACK_H
#define PG_STACK_H

#include "image.h"
#include "video.h"

typedef enum { PG_Q_LAPLACE = 0, PG_Q_GRADIENT, PG_Q_BRENNER, PG_Q_COUNT } PgQuality;
typedef enum { PG_ALIGN_CENTROID = 0, PG_ALIGN_PHASE, PG_ALIGN_COUNT } PgAlign;
typedef enum { PG_REF_BEST = 0, PG_REF_BEST_N, PG_REF_FRAME, PG_REF_COUNT } PgRef;

/* Marcas de cada cuadro. */
enum {
    PG_F_USER   = 1,   /* descartado a mano */
    PG_F_EMPTY  = 2,   /* sin planeta (nube, cuadro negro) */
    PG_F_EDGE   = 4,   /* el planeta toca el borde del cuadro */
    PG_F_USED   = 8,   /* entró en el apilado */
    PG_F_BADALIGN = 16 /* el alineado no encontró un pico claro */
};

typedef struct {
    int    roi;          /* lado de la ventana cuadrada (px); 0: automático, 1.6 × el tamaño del planeta */
    int    track;        /* 1: la ventana sigue al planeta en cada cuadro; 0: fija en (roi_x, roi_y) */
    int    roi_x, roi_y; /* centro de la ventana fija */
    double thresh;       /* umbral del centroide: fondo + thresh·(máximo − fondo) */
    PgQuality quality;
    double blur;         /* suavizado antes de medir la nitidez (σ en px), contra el ruido */
    PgAlign align;
    PgRef  ref;
    int    ref_n;        /* PG_REF_BEST_N: cuántos de los mejores se promedian */
    int    ref_frame;    /* PG_REF_FRAME: el cuadro elegido a mano */
    int    by_count;     /* 0: quedarse con keep_pct %; 1: con keep_n cuadros */
    double keep_pct;
    int    keep_n;
    double min_q;        /* además, descartar los de calidad relativa menor (0–1; 0 nada) */
    int    weight;       /* pesar por calidad */
    int    first, last;  /* rango de cuadros (last < 0: hasta el final) */
    int    interp;       /* corrimiento subpíxel al apilar: PG_INTERP_BILINEAR o PG_INTERP_LANCZOS */
    double drizzle;      /* 1: sin drizzle; 1.5, 2 o 3: el apilado sale esa cantidad de veces más grande */
    double drop;         /* drizzle: lado de la gota en píxeles de entrada (0,3–1; «pixfrac») */
    int    mode;         /* PG_MODE_DISC (planeta: se centra el disco) o PG_MODE_SURFACE (puntos de alineado) */
    int    ap_size;      /* superficie: lado de la ventana de cada punto de alineado (px) */
    double ap_min_bright;/* superficie: celdas más oscuras que esto × la mediana no tienen detalle (0,5) */
    int    mono;         /* apilar solo la luminancia (Sol en continuo, Luna): un plano */
    int    dust;         /* superficie: medir y quitar el polvo del sensor (Sol) */
} PgParams;

enum { PG_MODE_DISC = 0, PG_MODE_SURFACE = 1 };

enum { PG_INTERP_BILINEAR = 0, PG_INTERP_LANCZOS = 1 };

typedef struct {
    float q;             /* nitidez medida */
    float qn;            /* relativa al mejor (0–1) */
    float cx, cy;        /* centroide del planeta en el cuadro */
    float diam;          /* tamaño del planeta: lo más ancho de lo que pasa el umbral (px) */
    float bright;        /* brillo medio del planeta */
    float dx, dy;        /* corrección del alineado fino respecto del centroide */
    float peak;          /* relación pico/lóbulo de la correlación (PSR): confianza del alineado; 0 sin correlación */
    unsigned char flags;
} PgFrameInfo;

/* Avance: k de n; devolver distinto de 0 para cancelar. */
typedef int (*PgProgress)(int k, int n, const char *what, void *data);

void pg_params_default(PgParams *p);
/* Los parámetros de fábrica para un objetivo (clave en español: «Júpiter», «Sol», «Luna»…): los planetas,
 * disco y el mejor 25 %; el Sol, superficie con puntos de alineado de 200 px, solo luminancia y el mejor 50 %
 * (como AutoStakkert para manchas en luz blanca o continuo); la Luna, superficie con puntos de 150 px.
 * Cambia solo lo que depende del objetivo; el resto de p queda como está. */
void pg_params_for_target(const char *target, PgParams *p);
const char *pg_quality_name(PgQuality q);
const char *pg_align_name(PgAlign a);
const char *pg_ref_name(PgRef r);

/* Luminancia de un cuadro (1 o 3 planos) en lum (w·h). */
void pg_luminance(const float *frame, int w, int h, int nch, float *lum);

/* Planeta en la luminancia: centroide, diámetro aproximado y si toca el borde.
 * Devuelve 0 si lo encontró, −1 si el cuadro está vacío. */
int pg_find_planet(const float *lum, int w, int h, double thresh, double *cx, double *cy, double *diam,
                   double *bright, int *edge);

/* Nitidez de una ventana (luminancia), normalizada por su brillo. */
double pg_sharpness(const float *win, int n, PgQuality q, double blur);

/* Desplazamiento de img respecto de ref (ventanas n×n de luminancia) por correlación de fase,
 * con precisión de subpíxel: img(x) ≈ ref(x − d). peak: relación pico/lóbulo (más de ~8, confiable). 0 o −1. */
int pg_phase_shift(const float *ref, const float *img, int n, double *dx, double *dy, double *peak);

/* Primera pasada. fi: un elemento por cuadro del video. Devuelve el lado de la ventana usado
 * (> 0) o −1 si se canceló o falló (msg). */
int pg_analyze(PgVideo *v, const PgParams *p, PgFrameInfo *fi, PgProgress cb, void *cbd, char *msg, size_t msglen);

/* Marca PG_F_USED en los cuadros que entran según los parámetros (y los descartes); devuelve
 * cuántos. Recalcula qn. */
int pg_select(const PgParams *p, PgFrameInfo *fi, int n);

/* El cuadro de referencia: el mejor de los que entran (o el elegido). −1 si no hay. */
int pg_reference(const PgParams *p, const PgFrameInfo *fi, int n);

/* Segunda pasada: el apilado (roi × roi, con los canales del video) en *out. Llena dx, dy y peak
 * de los cuadros usados. 0, o −1 si se canceló o falló. */
int pg_stack(PgVideo *v, const PgParams *p, int roi, PgFrameInfo *fi, PmImage **out, PgProgress cb, void *cbd,
             char *msg, size_t msglen);

/* Lo mismo, y además *noise: la mitad de la diferencia entre los apilados de los cuadros pares e
 * impares (en luminancia). Tiene el mismo ruido que el apilado y casi nada de señal: con él se mide
 * cuánto aguanta cada capa de wavelets. */
int pg_stack_noise(PgVideo *v, const PgParams *p, int roi, PgFrameInfo *fi, PmImage **out, PmImage **noise,
                   PgProgress cb, void *cbd, char *msg, size_t msglen);

/* Recorta la ventana roi × roi del cuadro (nch planos) centrada en (cx, cy), con interpolación
 * bilineal; los píxeles fuera del cuadro quedan en NaN. */
void pg_crop(const float *frame, int w, int h, int nch, double cx, double cy, int roi, float *out);
/* Lo mismo con Lanczos-3 (6×6 vecinos): el corrimiento de una fracción de píxel no suaviza el detalle fino
 * como el bilineal (que con medio píxel deja pasar solo el 71 % a un período de 4 px). */
void pg_crop_lanczos(const float *frame, int w, int h, int nch, double cx, double cy, int roi, float *out);
/* Rango dinámico útil del apilado, en bits: log2(lo más brillante del planeta / ruido del apilado), con el ruido
 * del medio apilado (pg_stack_noise). El acumulador es de doble precisión y el FITS de 32 bits flotante: el
 * promedio de N cuadros de 8 bits toma valores entre los niveles enteros (el ruido de cada cuadro hace de
 * «dither») y el ruido baja √N. frame_bits (puede ser NULL): lo mismo para un cuadro solo (ruido × √n). −1 si no se
 * puede medir. */
double pg_stack_bits(const PmImage *stack, const PmImage *noise, int n, double *frame_bits);

/* Una imagen ampliada (o reducida) factor veces con Lanczos-3; los NaN quedan como 0. */
PmImage *pg_resample(const PmImage *in, double factor);

/* Escala de placa teórica (″/px) con el tamaño del píxel (µm) y la focal efectiva (mm). */
double pg_plate_scale(double pixel_um, double focal_mm);

/* El disco del planeta en una imagen: centro, ejes mayor y menor (px, de los momentos del disco
 * sobre la mitad del brillo) y ángulo del eje mayor (grados desde x, hacia y). 0 o −1. */
int pg_disc_measure(const PmImage *img, double *cx, double *cy, double *major, double *minor, double *angle);

#endif
