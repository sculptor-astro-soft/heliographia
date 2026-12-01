/* Heliographia — efeméride solar para la observación física del Sol.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 *
 * Posición del Sol de baja precisión (Meeus, Astronomical Algorithms, cap. 25)
 * y efemérides para observaciones físicas (cap. 29): ángulo de posición del
 * eje P, latitud del centro del disco B0, longitud de Carrington del centro
 * L0, semidiámetro y número de rotación de Carrington. Error muy por debajo
 * de 0.01° en los ángulos y de 0.1″ en el semidiámetro, sobrado para el
 * conteo y las coordenadas heliográficas. Se usa UT en lugar de TT (ΔT ≈ 70 s
 * mueve L0 menos de 0.01°).
 */
#ifndef HG_EPHEM_H
#define HG_EPHEM_H

#define HG_SUN_SD_1AU 959.63      /* semidiámetro fotosférico a 1 UA, ″ */

typedef struct {
    double jd;          /* fecha (UT) */
    double r_au;        /* distancia Tierra–Sol */
    double sd_arcsec;   /* semidiámetro aparente de la fotosfera */
    double lambda;      /* longitud aparente del Sol, grados */
    double P;           /* ángulo de posición del eje norte de rotación, grados (+ hacia el Este) */
    double B0;          /* latitud heliográfica del centro del disco, grados */
    double L0;          /* longitud de Carrington del centro del disco, grados [0, 360) */
    int    carrington;  /* número de la rotación de Carrington en curso */
    double carr_frac;   /* rotación con decimales: carrington + (360 − L0)/360 */
} HgSunEphem;

void   hg_sun_ephem(double jd, HgSunEphem *e);

/* Día juliano de una fecha y hora UT del calendario gregoriano. */
double hg_jd(int y, int mo, int d, int h, int mi, double s);
void   hg_cal(double jd, int *y, int *mo, int *d, int *h, int *mi, double *s);

/* "2026-12-01T13:45:00", "2026-12-01 13:45" o "2026-12-01". 1 si se pudo. */
int    hg_parse_iso(const char *s, double *jd);
/* "2026-12-01T13:45:00Z" (sep = 'T') o "2026-12-01 13:45" (sep = ' ', sin segundos ni Z). */
void   hg_fmt_iso(double jd, char *out, int len, char sep);
double hg_jd_now(void);

#endif
