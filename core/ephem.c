/* Heliographia — efeméride solar (Meeus, caps. 7, 25 y 29).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "ephem.h"

#include <math.h>
#include <stdio.h>
#include <time.h>

#define D2R (M_PI / 180.0)
#define R2D (180.0 / M_PI)

static double norm360(double a)
{
    a = fmod(a, 360.0);
    return a < 0 ? a + 360.0 : a;
}

double hg_jd(int y, int mo, int d, int h, int mi, double s)
{
    if (mo <= 2) { y--; mo += 12; }
    int a = y / 100, b = 2 - a + a / 4;
    double day = d + (h + mi / 60.0 + s / 3600.0) / 24.0;
    return floor(365.25 * (y + 4716)) + floor(30.6001 * (mo + 1)) + day + b - 1524.5;
}

void hg_cal(double jd, int *y, int *mo, int *d, int *h, int *mi, double *s)
{
    /* Redondeo a la milésima de segundo para no mostrar 59.9999 s. */
    jd = floor(jd * 86400000.0 + 0.5) / 86400000.0;
    double z = floor(jd + 0.5), f = jd + 0.5 - z;
    double alpha = floor((z - 1867216.25) / 36524.25);
    double a = z + 1 + alpha - floor(alpha / 4);
    double b = a + 1524, c = floor((b - 122.1) / 365.25);
    double dd = floor(365.25 * c), e = floor((b - dd) / 30.6001);
    *d = (int)(b - dd - floor(30.6001 * e));
    *mo = (int)(e < 14 ? e - 1 : e - 13);
    *y = (int)(*mo > 2 ? c - 4716 : c - 4715);
    double secs = f * 86400.0;
    *h = (int)(secs / 3600);
    secs -= *h * 3600.0;
    *mi = (int)(secs / 60);
    *s = secs - *mi * 60.0;
}

int hg_parse_iso(const char *str, double *jd)
{
    int y, mo, d, h = 0, mi = 0;
    double s = 0;
    char sep;
    if (!str) return 0;
    int n = sscanf(str, "%d-%d-%d%c%d:%d:%lf", &y, &mo, &d, &sep, &h, &mi, &s);
    if (n < 3) return 0;
    if (n > 3 && sep != 'T' && sep != ' ' && sep != 't') return 0;
    if (n > 3 && n < 6) return 0;   /* hora incompleta */
    if (mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 23 || mi < 0 || mi > 59 || s < 0 || s >= 61)
        return 0;
    *jd = hg_jd(y, mo, d, h, mi, s);
    return 1;
}

void hg_fmt_iso(double jd, char *out, int len, char sep)
{
    int y, mo, d, h, mi;
    double s;
    hg_cal(jd + (sep == ' ' ? 30.0 / 86400.0 : 0.5 / 86400.0), &y, &mo, &d, &h, &mi, &s);
    if (sep == ' ')
        snprintf(out, (size_t)len, "%04d-%02d-%02d %02d:%02d", y, mo, d, h, mi);
    else
        snprintf(out, (size_t)len, "%04d-%02d-%02dT%02d:%02d:%02dZ", y, mo, d, h, mi, (int)s);
}

double hg_jd_now(void)
{
    return 2440587.5 + (double)time(NULL) / 86400.0;
}

void hg_sun_ephem(double jd, HgSunEphem *e)
{
    double T = (jd - 2451545.0) / 36525.0;

    /* Cap. 25: posición del Sol de baja precisión. */
    double L0 = norm360(280.46646 + 36000.76983 * T + 0.0003032 * T * T);
    double M = norm360(357.52911 + 35999.05029 * T - 0.0001537 * T * T);
    double ecc = 0.016708634 - 0.000042037 * T - 0.0000001267 * T * T;
    double C = (1.914602 - 0.004817 * T - 0.000014 * T * T) * sin(M * D2R)
             + (0.019993 - 0.000101 * T) * sin(2 * M * D2R)
             + 0.000289 * sin(3 * M * D2R);
    double tl = L0 + C, nu = M + C;
    double R = 1.000001018 * (1 - ecc * ecc) / (1 + ecc * cos(nu * D2R));
    double Om = 125.04 - 1934.136 * T;
    double lam_ab = tl - 0.00569;                         /* con aberración */
    double lam_app = lam_ab - 0.00478 * sin(Om * D2R);    /* y nutación */
    double eps0 = 23.0 + (26.0 + (21.448 - T * (46.8150 + T * (0.00059 - T * 0.001813))) / 60.0) / 60.0;
    double eps = eps0 + 0.00256 * cos(Om * D2R);

    /* Cap. 29: efemérides para observaciones físicas del Sol. */
    double theta = norm360((jd - 2398220.0) * 360.0 / 25.38);
    double I = 7.25;
    double K = 73.6667 + 1.3958333 * (jd - 2396758.0) / 36525.0;
    double lk = (lam_ab - K) * D2R;
    double x = atan(-cos(lam_app * D2R) * tan(eps * D2R)) * R2D;
    double y = atan(-cos(lk) * tan(I * D2R)) * R2D;
    double B0 = asin(sin(lk) * sin(I * D2R)) * R2D;
    double eta = atan2(-sin(lk) * cos(I * D2R), -cos(lk)) * R2D;
    double Lc = norm360(eta - theta);

    e->jd = jd;
    e->r_au = R;
    e->sd_arcsec = HG_SUN_SD_1AU / R;
    e->lambda = norm360(lam_app);
    e->P = x + y;
    e->B0 = B0;
    e->L0 = Lc;
    /* Rotación de Carrington: comienza cuando L0 pasa por 360°/0°
     * (Meeus 29: JDE = 2398140.2270 + 27.2752316 C, sin los términos chicos). */
    double cf = (jd - 2398140.2270) / 27.2752316;
    double frac = (360.0 - Lc) / 360.0;
    e->carrington = (int)floor(cf - frac + 0.5);
    e->carr_frac = e->carrington + frac;
}
