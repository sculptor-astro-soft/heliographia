/* Planetographia — apilado de superficie con puntos de alineado (Sol, Luna, planetas grandes).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 *
 * Cuando el objeto llena el cuadro (un pedazo del Sol a f/15, la Luna) no hay disco que centrar y el seeing
 * no mueve todo junto: cada parte del campo se corre distinto (el campo de 8′ es mucho más grande que la zona
 * donde el seeing es parejo, de pocos segundos de arco). Como AutoStakkert en modo «Surface»:
 *
 *   1. pg_surface_analyze: cada cuadro se lee una vez; se mide su corrimiento global contra el primero
 *      (correlación de fase sobre la luminancia reducida 4 veces) y la nitidez de cada celda de una grilla
 *      (celdas de ap/2 de paso). Solo quedan números.
 *   2. pg_surface_stack: una referencia con el promedio de los mejores cuadros; después, en cada cuadro, el
 *      corrimiento local de cada punto de alineado (correlación de fase reducida + Lucas-Kanade a resolución
 *      completa), y cada celda suma su ventana (ap × ap, Lanczos-3, pesada con un coseno²) solo de los cuadros
 *      donde esa celda está entre las mejores. Los cosenos² de celdas vecinas suman 1: no se ven costuras.
 *
 * Las celdas sin detalle (fuera del disco, cielo) usan el corrimiento global y los mejores cuadros globales.
 * Coordenadas: las del lugar donde más estuvo el campo (la mediana de los corrimientos): el Sol sin
 * seguimiento cruza el cuadro y se recentra a mano. El polvo del sensor (que no se mueve con el Sol y atrae
 * el alineado a «corrimiento cero») se mide en el promedio de los cuadros y se divide antes de todo.
 */
#ifndef PG_SURFACE_H
#define PG_SURFACE_H
#include "stack.h"

typedef struct {
    int w, h;              /* tamaño del cuadro */
    int ap;                /* lado de la ventana de cada punto de alineado (px) */
    int step, ntx, nty, nt;   /* celdas de mezcla: paso ap/2 */
    int cstep, ncx, ncy, nc;  /* puntos de alineado (correlación): paso ap */
    int nframes;
    float *q;              /* nframes × nt: nitidez de cada celda en cada cuadro */
    unsigned char *flat;   /* nt: celda sin detalle (oscura, fuera del disco) */
    unsigned char *cflat;  /* nc: punto de alineado sin detalle: usa el corrimiento global */
    float median;          /* brillo mediano del primer cuadro (luminancia) */
    float ox, oy;          /* el lienzo: corrimiento mediano de los cuadros (el lugar donde más estuvo el campo) */
    float *dust;           /* w × h: polvo del sensor (1 sin polvo); cada cuadro se divide por esto. NULL: no */
} PgSurface;

void pg_surface_free(PgSurface *s);

/* Primera pasada. Llena fi (q, qn, dx, dy = corrimiento global contra el primer cuadro, flags) y s.
 * Devuelve el número de celdas (> 0) o −1 (msg). */
int pg_surface_analyze(PgVideo *v, const PgParams *p, PgFrameInfo *fi, PgSurface *s, PgProgress cb, void *cbd,
                       char *msg, size_t msglen);

/* Segunda pasada: el apilado del campo entero (con los canales del video, o la luminancia si p->mono)
 * en *out, y el ruido (medio apilado de pares contra impares, en luminancia) en *noise (puede ser NULL).
 * Marca PG_F_USED en los cuadros que entraron en alguna celda. 0 o −1. */
int pg_surface_stack(PgVideo *v, const PgParams *p, PgFrameInfo *fi, PgSurface *s, PmImage **out,
                     PmImage **noise, PgProgress cb, void *cbd, char *msg, size_t msglen);

/* El corrimiento del punto de alineado c de un cuadro, ya medido en la segunda pasada, no se guarda; esto
 * da la posición del centro de la celda t (para dibujar la grilla). */
void pg_surface_cell(const PgSurface *s, int t, int *x, int *y);
void pg_surface_ap(const PgSurface *s, int c, int *x, int *y);

#endif
