/* Heliographia — genera una sesión sintética: varios cuadros FITS de un Sol
 * con oscurecimiento al limbo y manchas, como con el refractor 80 f/15 + SV205.
 * Uso: tests/mksession DIR
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "../core/ephem.h"
#include "../core/fits.h"
#include "../core/header.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define W 3264
#define H 2448

typedef struct { double u, v, r, depth; } Spot;   /* en radios solares */

static const Spot SPOTS[] = {
    { -0.62, 0.30, 0.012, 0.25 }, { -0.60, 0.31, 0.006, 0.35 }, { -0.585, 0.295, 0.003, 0.6 },
    { 0.10, -0.20, 0.010, 0.3 }, { 0.115, -0.21, 0.004, 0.5 },
    { 0.55, 0.05, 0.0025, 0.6 },
};

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    double jd = hg_jd(2026, 12, 1, 13, 45, 0);
    HgSunEphem e;
    hg_sun_ephem(jd, &e);
    double R = e.sd_arcsec / (206.264806 * 1.45 / 1200);
    /* centro del disco en cada cuadro (píxeles) */
    const double C[][2] = { { 0.62 * R + 900, -0.30 * R + 1100 },    /* limbo izquierdo, grupo 1 */
                            { -0.10 * R + 1600, 0.20 * R + 1300 },   /* centro, grupo 2, sin limbo */
                            { -0.55 * R + 1400, -0.05 * R + 1200 } };/* grupo 3, sin limbo */
    srand(1);
    for (int k = 0; k < 3; k++) {
        PmImage *img = pm_image_new(W, H, 1);
        img->hdr = pm_header_new();
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                double u = (x - C[k][0]) / R, v = (y - C[k][1]) / R, rho2 = u * u + v * v, val = 300;
                if (rho2 < 1) {
                    double mu = sqrt(1 - rho2);
                    val = 300 + 30000 * (1 - 0.6 * (1 - mu));
                    for (size_t s = 0; s < sizeof SPOTS / sizeof *SPOTS; s++) {
                        double d = hypot(u - SPOTS[s].u, v - SPOTS[s].v);
                        if (d < SPOTS[s].r) val *= SPOTS[s].depth;
                        else if (d < 2.2 * SPOTS[s].r && SPOTS[s].r > 0.005) val *= 0.8;
                    }
                } else if (rho2 < 1.0005) val = 300 + 30000 * 0.4 * (1 - (sqrt(rho2) - 1) / 0.00025);
                img->data[(size_t)y * W + x] = (float)(val + (rand() % 201 - 100));
            }
        char date[40];
        hg_fmt_iso(jd + k * 60 / 86400.0, date, sizeof date, 'T');
        date[19] = 0;
        pm_header_set_str(img->hdr, "DATE-OBS", date, "inicio, UT");
        pm_header_set_double(img->hdr, "EXPTIME", 0.002, "s");
        pm_header_set_double(img->hdr, "FOCALLEN", 1200, "mm");
        pm_header_set_double(img->hdr, "XPIXSZ", 1.45, "um");
        pm_header_set_str(img->hdr, "INSTRUME", "SVBONY SV205", NULL);
        char path[1024], msg[256];
        snprintf(path, sizeof path, "%s/sol-%02d.fits", dir, k + 1);
        if (pm_fits_write(path, img, 16, msg, sizeof msg) != 0) { fprintf(stderr, "%s\n", msg); return 1; }
        printf("%s  centro (%.1f, %.1f) radio %.1f\n", path, C[k][0], C[k][1], R);
        pm_image_free(img);
    }
    return 0;
}
