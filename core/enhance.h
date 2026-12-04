/* Planetographia — realce del apilado: wavelets, color y ajustes.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 *
 * El apilado (stack.fits) no se toca: el realce es una receta (PgEnhance) que se aplica al
 * apilado cada vez, se guarda en la ficha y se puede rehacer. Orden de los pasos:
 *   1. alinear los canales R y B contra G (la dispersión de la atmósfera los separa);
 *   2. wavelets: 6 capas de detalle, cada una multiplicada por (1 + ganancia) después de quitarle el ruido
 *      (umbral suave en σ de la capa). Dos esquemas: diádico (à trous B3-spline, capas de 1, 2, 4, 8, 16 y
 *      32 px) o lineal como RegiStax (diferencias de gaussianas de σ = primera, primera + paso, …: por
 *      omisión 1, 2, 3, 4, 5 y 6 px, todas donde está el detalle de un telescopio chico);
 *   3. balance de blancos (ganancias por canal) y saturación;
 *   4. niveles: negro, blanco, gamma, brillo y contraste;
 *   5. rotación y espejos.
 * Todo en float; la salida queda en [0, 1].
 */
#ifndef PG_ENHANCE_H
#define PG_ENHANCE_H

#include "image.h"

#define PG_WL_LAYERS 6

enum { PG_WL_DYADIC = 0, PG_WL_LINEAR = 1 };
typedef struct {
    int    type;                   /* PG_WL_DYADIC o PG_WL_LINEAR */
    double first, step;            /* lineal: σ de la primera capa y cuánto crece por capa (px) */
} PgWlScheme;

/* El tamaño (px) de la capa k, para mostrarlo: 1, 2, 4… en el diádico; el σ en el lineal. */
double pg_wl_layer_size(const PgWlScheme *sc, int k);

typedef struct {
    /* wavelets */
    PgWlScheme wl;
    double gain[PG_WL_LAYERS];     /* 0: la capa queda igual; 5: el detalle se multiplica por 6 */
    double denoise[PG_WL_LAYERS];  /* umbral de ruido en σ de la capa (0 sin quitar ruido) */
    int    wl_lum;                 /* 1: realzar solo la luminancia (no levanta el ruido de color) */
    /* enfoque final: máscara de desenfoque como «Enfocar» de GIMP (después de las wavelets; respeta wl_lum) */
    double usm_radius;             /* σ del desenfoque, px */
    double usm_amount;             /* 0: nada; 0,5 suave; 1: el detalle de ese tamaño se duplica */
    double usm_threshold;          /* diferencias menores que esto (fracción del blanco) no se tocan: no levanta ruido */
    /* color */
    double shift[3][2];            /* corrimiento de cada canal (x, y) en px; G suele quedar en 0 */
    double wb[3];                  /* ganancias de R, G y B */
    double saturation;             /* 1: igual */
    /* niveles (sobre el resultado normalizado a [0, 1] con el máximo del apilado) */
    double black, white;           /* en [0, 1] */
    double gamma;                  /* salida = t^(1/gamma) */
    double brightness;             /* −1 a 1, se suma */
    double contrast;               /* 1: igual; alrededor de 0,5 */
    /* geometría */
    double rotate;                 /* grados, sentido antihorario */
    int    flip_h, flip_v;
} PgEnhance;

void pg_enhance_default(PgEnhance *e);
/* ¿Hace algo la receta? (0 si es la identidad) */
int  pg_enhance_active(const PgEnhance *e);

/* La receta entera: una imagen nueva, en [0, 1], del mismo tamaño (o más grande si se rota). */
PmImage *pg_enhance_apply(const PmImage *stack, const PgEnhance *e);

/* Los pasos 1 a 3 (sin niveles ni geometría), normalizada al percentil 99.95 = 1: para los niveles
 * automáticos y el histograma. */
PmImage *pg_enhance_pre(const PmImage *stack, const PgEnhance *e);

/* Pasos sueltos (en el lugar). */
void pg_wavelets(PmImage *img, const PgWlScheme *sc, const double *gain, const double *denoise, int lum_only);
void pg_shift_channel(PmImage *img, int c, double dx, double dy);
void pg_unsharp(PmImage *img, double radius, double amount, double threshold, int lum_only);
/* Corrimiento de R y B respecto de G por correlación de fase (subpíxel) sobre el planeta. */
int  pg_rgb_measure(const PmImage *img, double shift[3][2]);
/* Balance de blancos automático: el planeta (lo que pasa la mitad del brillo) sale gris en promedio. */
void pg_auto_wb(const PmImage *img, const double shift[3][2], double wb[3]);
/* Negro y blanco automáticos: el fondo en 0 y lo más brillante del planeta (percentil 99.9) en target (0–1; 0: 0,80),
 * lineal (gamma 1). Sobre la imagen ya con wavelets y balance, normalizada. */
void pg_auto_levels(const PmImage *norm, double target, double *black, double *white);
/* Hasta dónde llega lo más brillante del planeta en la imagen final, por planeta (clave en español). En los finales
 * del usuario: Saturno 0,56, Júpiter 0,68, Venus 0,95; un Saturno a 0,80 se ve demasiado brillante y el del usuario,
 * algo oscuro (según él): se usa el intermedio, Saturno 0,68, Júpiter 0,72. */
double pg_planet_brightness(const char *planet);

/* La pista para las wavelets.
 * Con el apilado y su ruido (la mitad de la diferencia entre los apilados de cuadros pares e impares,
 * pg_stack_noise) se mide en el planeta, para cada capa, el detalle (señal) y el ruido. El ruido de
 * una capa multiplicada por F se ve como grano: la sugerencia es la ganancia más alta que deja el grano
 * de cada capa por debajo de un presupuesto, sin pasar los topes de uso común (las capas grandes casi
 * no se tocan: hacen halos). */
/* El telescopio: con él se sabe hasta qué detalle llega (la frecuencia de corte λ·F/D) y cuánto
 * atenúa cada escala (la MTF de una abertura circular sin obstrucción). */
typedef struct {
    double aperture_mm;            /* 0: sin datos del telescopio */
    double focal_mm;               /* focal efectiva (con la barlow, o la medida con el disco) */
    double pixel_um;
    double lambda_um;              /* 0,55 para color o luminancia */
} PgOptics;

typedef struct {
    double signal[PG_WL_LAYERS];   /* detalle de la capa en el planeta (desviación, sin el ruido) */
    double noise[PG_WL_LAYERS];    /* ruido de la capa en el planeta */
    double snr[PG_WL_LAYERS];
    double brightness;             /* brillo medio del planeta (normalizado) */
    double gain[PG_WL_LAYERS];     /* ganancia sugerida */
    double denoise[PG_WL_LAYERS];  /* quitar ruido sugerido */
    int    have_noise;             /* 0 si no había medio apilado (ruido estimado de la capa 1) */
    /* con los datos del telescopio */
    int    have_optics;
    double cutoff_px;              /* el detalle más fino posible: período de la frecuencia de corte (px) */
    double cutoff_arcsec;
    double oversampling;           /* píxel de Nyquist / píxel (1 = justo; 2.8 = sobremuestreado) */
    double beyond[PG_WL_LAYERS];   /* fracción de la capa más allá del corte (solo ruido) */
    double mtf[PG_WL_LAYERS];      /* cuánto deja pasar el telescopio en esa escala (0–1) */
    double optics_gain[PG_WL_LAYERS]; /* el realce que devuelve lo que el telescopio atenuó, sin pasarse */
    double usm_radius, usm_amount; /* enfocar al final sugerido (el usuario eligió 1,5 px y 1,2 al límite) */
} PgWaveletHint;

/* Cómo queda una receta: medidas para avisar antes de que la imagen se arruine. */
typedef struct {
    double grain;                  /* grano: ruido realzado, en % del brillo del planeta */
    double layer_grain[PG_WL_LAYERS];
    double clip;                   /* % del planeta quemado (en 1) */
    double halo;                   /* halo oscuro junto al borde, en % de la escala de la imagen final */
    double rim;                    /* borde brillante: cuánto pasa el borde al interior, en % */
    int    level[PG_WL_LAYERS];    /* por capa: 0 bien, 1 cuidado, 2 se arruina */
    int    overall;                /* 0, 1 o 2 */
} PgCheck;

/* optics puede ser NULL: entonces la sugerencia usa topes de uso común. Con el telescopio, la capa que
 * queda más allá del corte no se realza (se le quita ruido) y las demás se realzan hasta devolver lo que
 * la difracción atenuó, sin pasarse (pasarse hace anillos alrededor de los bordes). */
/* sc: el esquema de las capas (NULL: diádico). bold: 0 prudente; 1 al límite (como los finales afilados a mano
 * hasta antes de ver artefactos: más grano permitido y la capa más fina con quitar ruido). */
enum { PG_HINT_SAFE = 0, PG_HINT_BOLD = 1 };
int  pg_wavelet_hint(const PmImage *stack, const PmImage *noise, const PgOptics *optics, const PgWlScheme *sc, int bold,
                     PgWaveletHint *h);
void pg_enhance_check(const PmImage *stack, const PmImage *noise, const PgOptics *optics, const PgEnhance *e, PgCheck *c);

/* Dispersión atmosférica: la atmósfera separa los colores en la vertical, más cuanto más bajo está el
 * planeta. Índice del aire de Edlén (1966), corregido por presión y temperatura; refracción ≈ (n − 1)·tan z.
 * Longitudes de onda efectivas de los canales de una cámara color: R 0,60, G 0,53, B 0,47 µm. */
#define PG_LAMBDA_R 0.60
#define PG_LAMBDA_G 0.53
#define PG_LAMBDA_B 0.47
/* Separación (″) entre dos longitudes de onda (µm) a la altura alt (grados). */
double pg_dispersion(double alt_deg, double lambda1, double lambda2, double p_hpa, double t_c);
/* La altura (grados) a la que la separación entre R y B sería sep (″); −1 si no se puede. */
double pg_dispersion_altitude(double sep_arcsec, double p_hpa, double t_c);

/* Histograma de la luminancia (n casillas sobre [0, 1]) de una imagen en [0, 1]. */
void pg_histogram(const PmImage *img, int n, unsigned *h);

/* La receta en texto «clave=valor;…» para la ficha y la línea de comandos, y al revés. */
void pg_enhance_to_text(const PgEnhance *e, char *out, size_t n);
int  pg_enhance_from_text(PgEnhance *e, const char *s);

#endif
