/* Heliographia — apilado de un video solar con el motor de Planetographia.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 *
 * core/video, stack, surface, fft y enhance son copia de Planetographia (no se tocan aquí: las
 * mejoras se hacen allá y se vuelven a copiar). Este módulo es el pegamento:
 *
 *   - parámetros del Sol (superficie con puntos de alineado, un plano, el mejor N % por celda), con
 *     el punto de alineado en SEGUNDOS DE ARCO: 50″ son 200 px con la SV205 a f/15 y ~30 px con un
 *     celular afocal; el tamaño que importa es el de la zona donde el seeing es parejo, no los píxeles;
 *   - el apilado y su ruido (pares contra impares) se dan vuelta a la convención de Heliographia
 *     (fila 0 abajo, como FITS; Planetographia trabaja con la fila 0 arriba, como el video);
 *   - se guardan como FITS de 32 bits flotantes, con DATE-OBS a la mitad de los cuadros usados;
 *   - una versión realzada (wavelets con la pista PRUDENTE según el ruido medido) solo para ver y
 *     marcar: las wavelets dejan anillos alrededor de las manchas que pasarían por poros, así que el
 *     limbo, el conteo y la detección usan siempre el apilado sin realzar. Por omisión la pista «al
 *     límite» de Planetographia (la que iguala los finales de RegiStax del usuario); la prudente queda
 *     como opción.
 */
#ifndef HG_SOLARSTACK_H
#define HG_SOLARSTACK_H

#include <stddef.h>
#include "stack.h"

typedef struct {
    double keep_pct;      /* el mejor N % de los cuadros en cada celda (50) */
    double ap_arcsec;     /* lado del punto de alineado en segundos de arco (50) */
    int    ap_px;         /* si > 0, en píxeles (manda sobre ap_arcsec) */
    int    enhance;       /* versión realzada para ver: 0 ninguna, 1 prudente, 2 al límite (como Planetographia) */
    double aperture_mm, focal_mm, pixel_um;   /* el telescopio, para la pista de las wavelets (0: sin datos) */
} HgStackOpts;

typedef struct {
    int    w, h;          /* tamaño del apilado (recortado a lo que recibió peso) */
    int    video_w, video_h;
    int    used, total;   /* cuadros que entraron en alguna celda / cuadros del video */
    int    ap_px;         /* punto de alineado usado */
    double keep_pct;
    double jd;            /* mitad de los cuadros usados (UT); 0 si el video no trae tiempos */
    double bits;          /* rango dinámico útil del apilado (bits), −1 si no se pudo medir */
} HgStackInfo;

void hg_stack_opts_default(HgStackOpts *o);
/* Lado del punto de alineado en píxeles para una escala (″/px; 0 si no se sabe: 200 px). */
int  hg_stack_ap_px(const HgStackOpts *o, double scale);

/* Apila el video (SER, AVI o una imagen de una secuencia) y escribe out_fits (el apilado), y si no
 * son NULL out_noise (el medio apilado de ruido) y out_enh (la versión realzada, si o->enhance).
 * jd_hint: fecha a usar si el video no trae tiempos (0: ninguna). cb puede devolver distinto de 0
 * para cancelar. 0 o −1 con el motivo en err. */
int  hg_stack_video(const char *video, const HgStackOpts *o, double scale, double jd_hint, const char *out_fits,
                    const char *out_noise, const char *out_enh, HgStackInfo *info, PgProgress cb, void *cbd,
                    char *err, size_t errlen);

/* Da vuelta una imagen de arriba abajo (cambia de la convención del video a la de FITS). */
void hg_flip_rows(PmImage *img);

#endif
