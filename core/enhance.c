/* Planetographia — realce del apilado: wavelets, color y ajustes.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "enhance.h"
#include "stack.h"
#include "fft.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <string.h>

void pg_enhance_default(PgEnhance *e)
{
    memset(e, 0, sizeof *e);
    e->wl.type = PG_WL_DYADIC;
    e->wl.first = 1;
    e->wl.step = 1;
    e->wl_lum = 1;
    e->usm_radius = 1.5;
    for (int c = 0; c < 3; c++) e->wb[c] = 1;
    e->saturation = 1;
    e->black = 0;
    e->white = 1;
    e->gamma = 1;
    e->contrast = 1;
}

int pg_enhance_active(const PgEnhance *e)
{
    PgEnhance d;
    pg_enhance_default(&d);
    return memcmp(e, &d, sizeof d) != 0;
}

static int cmpf(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y;
}

/* Percentil p (0–1) de los valores finitos de un arreglo (con muestreo si es grande). */
static double percentile(const float *v, size_t n, double p)
{
    size_t step = n > 400000 ? n / 400000 : 1, m = 0;
    float *s = malloc(sizeof(float) * (n / step + 1));
    if (!s) return 0;
    for (size_t k = 0; k < n; k += step)
        if (v[k] == v[k]) s[m++] = v[k];
    if (!m) { free(s); return 0; }
    qsort(s, m, sizeof(float), cmpf);
    double r = s[(size_t)(p * (m - 1))];
    free(s);
    return r;
}

/* ------------------------------------------------------------------ wavelets */

/* Suavizado B3-spline [1 4 6 4 1]/16 con huecos de «step» píxeles, separable, borde espejado. */
static void b3_smooth(const float *in, float *out, float *tmp, int w, int h, int step)
{
    static const float K[5] = { 1 / 16.f, 4 / 16.f, 6 / 16.f, 4 / 16.f, 1 / 16.f };
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float acc = 0;
            for (int k = -2; k <= 2; k++) {
                int xx = x + k * step;
                while (xx < 0 || xx >= w) xx = xx < 0 ? -xx : 2 * (w - 1) - xx;
                acc += K[k + 2] * in[(size_t)y * w + xx];
            }
            tmp[(size_t)y * w + x] = acc;
        }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float acc = 0;
            for (int k = -2; k <= 2; k++) {
                int yy = y + k * step;
                while (yy < 0 || yy >= h) yy = yy < 0 ? -yy : 2 * (h - 1) - yy;
                acc += K[k + 2] * tmp[(size_t)yy * w + x];
            }
            out[(size_t)y * w + x] = acc;
        }
}

/* Suavizado gaussiano separable (σ en px), con los bordes en espejo. */
static void gauss_smooth(const float *in, float *out, float *tmp, int w, int h, double sigma)
{
    int R = (int)ceil(3 * sigma);
    if (R < 1) R = 1;
    double *K = malloc(sizeof(double) * (2 * R + 1)), s = 0;
    if (!K) { memcpy(out, in, sizeof(float) * (size_t)w * h); return; }
    for (int k = -R; k <= R; k++) { K[k + R] = exp(-0.5 * k * k / (sigma * sigma)); s += K[k + R]; }
    for (int k = 0; k <= 2 * R; k++) K[k] /= s;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            double acc = 0;
            for (int k = -R; k <= R; k++) {
                int xx = x + k;
                while (xx < 0 || xx >= w) xx = xx < 0 ? -xx : 2 * (w - 1) - xx;
                if (xx < 0) xx = 0;
                acc += K[k + R] * in[(size_t)y * w + xx];
            }
            tmp[(size_t)y * w + x] = (float)acc;
        }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            double acc = 0;
            for (int k = -R; k <= R; k++) {
                int yy = y + k;
                while (yy < 0 || yy >= h) yy = yy < 0 ? -yy : 2 * (h - 1) - yy;
                if (yy < 0) yy = 0;
                acc += K[k + R] * tmp[(size_t)yy * w + x];
            }
            out[(size_t)y * w + x] = (float)acc;
        }
    free(K);
}

static double lin_sigma(const PgWlScheme *sc, int k)
{
    double f = sc->first > 0.3 ? sc->first : 0.3, st = sc->step > 0.1 ? sc->step : 0.1;
    return f + k * st;
}

double pg_wl_layer_size(const PgWlScheme *sc, int k)
{
    if (sc && sc->type == PG_WL_LINEAR) return lin_sigma(sc, k);
    return (double)(1 << k);
}

/* Las 6 capas de detalle y el residuo de un plano (lay[k] y res, cada uno w·h): in = res + Σ lay[k]. */
static int wl_split(const float *in, int w, int h, const PgWlScheme *sc, float **lay, float *res)
{
    size_t np = (size_t)w * h;
    float *cur = malloc(sizeof(float) * np), *nxt = malloc(sizeof(float) * np), *tmp = malloc(sizeof(float) * np);
    if (!cur || !nxt || !tmp) { free(cur); free(nxt); free(tmp); return -1; }
    memcpy(cur, in, sizeof(float) * np);
    int lin = sc && sc->type == PG_WL_LINEAR;
    for (int k = 0; k < PG_WL_LAYERS; k++) {
        if (lin) {
            double sg = lin_sigma(sc, k);
            if (6 * sg >= (w < h ? w : h)) memcpy(nxt, cur, sizeof(float) * np);
            else gauss_smooth(in, nxt, tmp, w, h, sg);   /* cada nivel, del original: sin acumular errores */
        } else {
            int step = 1 << k;
            if (step * 4 >= (w < h ? w : h)) memcpy(nxt, cur, sizeof(float) * np); /* más grande que la imagen */
            else b3_smooth(cur, nxt, tmp, w, h, step);
        }
        for (size_t i = 0; i < np; i++) lay[k][i] = cur[i] - nxt[i];
        float *t = cur; cur = nxt; nxt = t;
    }
    if (res) memcpy(res, cur, sizeof(float) * np);
    free(cur); free(nxt); free(tmp);
    return 0;
}

/* Un plano: c ← residuo + Σ (1 + g_k)·umbral(w_k). */
static void wavelet_plane(float *c, int w, int h, const PgWlScheme *sc, const double *gain, const double *denoise)
{
    size_t np = (size_t)w * h;
    float *lay[PG_WL_LAYERS], *res = malloc(sizeof(float) * np), *tmp = malloc(sizeof(float) * np);
    int ok = res && tmp;
    for (int k = 0; k < PG_WL_LAYERS; k++) { lay[k] = malloc(sizeof(float) * np); if (!lay[k]) ok = 0; }
    if (ok && !wl_split(c, w, h, sc, lay, res)) {
        for (size_t i = 0; i < np; i++) c[i] = res[i];
        for (int k = 0; k < PG_WL_LAYERS; k++) {
            float *d = lay[k];
            double thr = 0;
            if (denoise[k] > 0) {
                /* σ de la capa con la desviación absoluta mediana: robusta frente al detalle real. */
                for (size_t i = 0; i < np; i++) tmp[i] = fabsf(d[i]);
                thr = denoise[k] * percentile(tmp, np, 0.5) / 0.6745;
            }
            double g = 1 + gain[k];
            for (size_t i = 0; i < np; i++) {
                double v = d[i];
                if (thr > 0) v = v > thr ? v - thr : v < -thr ? v + thr : 0;
                c[i] += (float)(g * v);
            }
        }
    }
    for (int k = 0; k < PG_WL_LAYERS; k++) free(lay[k]);
    free(res); free(tmp);
}

void pg_wavelets(PmImage *img, const PgWlScheme *sc, const double *gain, const double *denoise, int lum_only)
{
    int any = 0;
    for (int k = 0; k < PG_WL_LAYERS; k++) if (gain[k] != 0 || denoise[k] > 0) any = 1;
    if (!any) return;
    int w = img->w, h = img->h;
    size_t np = (size_t)w * h;
    if (img->nchan < 3 || !lum_only) {
        for (int c = 0; c < img->nchan; c++) wavelet_plane(pm_plane(img, c), w, h, sc, gain, denoise);
        return;
    }
    /* Solo la luminancia: se realza Y y la diferencia se suma por igual a los tres canales. */
    float *L = malloc(sizeof(float) * np), *L0 = malloc(sizeof(float) * np);
    if (!L || !L0) { free(L); free(L0); return; }
    pg_luminance(img->data, w, h, 3, L);
    memcpy(L0, L, sizeof(float) * np);
    wavelet_plane(L, w, h, sc, gain, denoise);
    for (int c = 0; c < 3; c++) {
        float *p = pm_plane(img, c);
        for (size_t i = 0; i < np; i++) p[i] += L[i] - L0[i];
    }
    free(L);
    free(L0);
}

/* Máscara de desenfoque (la de GIMP: radio, cantidad, umbral) sobre un plano. */
static void usm_plane(float *c, int w, int h, double radius, double amount, double thr)
{
    size_t np = (size_t)w * h;
    float *b = malloc(sizeof(float) * np), *tmp = malloc(sizeof(float) * np);
    if (b && tmp) {
        gauss_smooth(c, b, tmp, w, h, radius);
        for (size_t i = 0; i < np; i++) {
            double d = c[i] - b[i];
            if (fabs(d) < thr) continue;
            c[i] = (float)(c[i] + amount * d);
        }
    }
    free(b); free(tmp);
}

void pg_unsharp(PmImage *img, double radius, double amount, double threshold, int lum_only)
{
    if (amount <= 0 || radius <= 0.1) return;
    int w = img->w, h = img->h;
    size_t np = (size_t)w * h;
    if (img->nchan < 3 || !lum_only) {
        for (int c = 0; c < img->nchan; c++) usm_plane(pm_plane(img, c), w, h, radius, amount, threshold);
        return;
    }
    float *L = malloc(sizeof(float) * np), *L0 = malloc(sizeof(float) * np);
    if (!L || !L0) { free(L); free(L0); return; }
    pg_luminance(img->data, w, h, 3, L);
    memcpy(L0, L, sizeof(float) * np);
    usm_plane(L, w, h, radius, amount, threshold);
    for (int c = 0; c < 3; c++) {
        float *p = pm_plane(img, c);
        for (size_t i = 0; i < np; i++) p[i] += L[i] - L0[i];
    }
    free(L); free(L0);
}

/* ------------------------------------------------------------------ color */

void pg_shift_channel(PmImage *img, int c, double dx, double dy)
{
    if (c >= img->nchan || (fabs(dx) < 1e-4 && fabs(dy) < 1e-4)) return;
    int w = img->w, h = img->h;
    float *p = pm_plane(img, c), *o = malloc(sizeof(float) * (size_t)w * h);
    if (!o) return;
    /* nuevo(x) = viejo(x + d), bilineal, el borde repetido */
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            double sx = x + dx, sy = y + dy;
            if (sx < 0) sx = 0;
            if (sy < 0) sy = 0;
            if (sx > w - 1) sx = w - 1;
            if (sy > h - 1) sy = h - 1;
            int x0 = (int)sx, y0 = (int)sy, x1 = x0 + 1 < w ? x0 + 1 : x0, y1 = y0 + 1 < h ? y0 + 1 : y0;
            double fx = sx - x0, fy = sy - y0;
            o[(size_t)y * w + x] = (float)((1 - fx) * (1 - fy) * p[(size_t)y0 * w + x0] + fx * (1 - fy) * p[(size_t)y0 * w + x1] +
                                           (1 - fx) * fy * p[(size_t)y1 * w + x0] + fx * fy * p[(size_t)y1 * w + x1]);
        }
    memcpy(p, o, sizeof(float) * (size_t)w * h);
    free(o);
}

/* Corrimiento de b respecto de a (n×n) por correlación cruzada común (sin blanquear el espectro): con
 * cámaras color, los tres canales comparten el ruido del debayer en el mismo lugar, y la correlación de
 * fase se queda con ese pico en cero. Cada canal se usa recortado sobre su propio umbral (solo el
 * planeta) y normalizado por su máximo. */
static int xcorr_shift(const float *ca, const float *cb, int n, double *dx, double *dy)
{
    int N = 16;
    while (N < n) N <<= 1;
    size_t NN = (size_t)N * N;
    float *A = calloc(2 * NN, sizeof(float)), *B = calloc(2 * NN, sizeof(float));
    if (!A || !B) { free(A); free(B); return -1; }
    const float *src[2] = { ca, cb };
    float *dst[2] = { A, B };
    for (int q = 0; q < 2; q++) {
        double mx = 0;
        for (size_t i = 0; i < (size_t)n * n; i++) if (src[q][i] > mx) mx = src[q][i];
        double t = 0.15 * mx, sc = mx > t ? 1 / (mx - t) : 1, mean = 0;
        for (size_t i = 0; i < (size_t)n * n; i++) mean += src[q][i] > t ? (src[q][i] - t) * sc : 0;
        mean /= (double)n * n;
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++) {
                float v = src[q][(size_t)y * n + x];
                dst[q][2 * ((size_t)y * N + x)] = (float)((v > t ? (v - t) * sc : 0) - mean);
            }
    }
    if (pm_fft2d(A, N, N, 0) || pm_fft2d(B, N, N, 0)) { free(A); free(B); return -1; }
    for (size_t k = 0; k < NN; k++) {
        double ar = A[2 * k], ai = A[2 * k + 1], br = B[2 * k], bi = B[2 * k + 1];
        A[2 * k] = (float)(br * ar + bi * ai);
        A[2 * k + 1] = (float)(bi * ar - br * ai);
    }
    free(B);
    pm_fft2d(A, N, N, 1);
    size_t best = 0;
    for (size_t k = 1; k < NN; k++) if (A[2 * k] > A[2 * best]) best = k;
    int px = (int)(best % N), py = (int)(best / N);
#define AT(x, y) A[2 * ((size_t)((((y) % N) + N) % N) * N + (size_t)((((x) % N) + N) % N))]
    double c = AT(px, py), l = AT(px - 1, py), r = AT(px + 1, py), u = AT(px, py - 1), d = AT(px, py + 1);
#undef AT
    double fx = fabs(l - 2 * c + r) > 1e-20 ? 0.5 * (l - r) / (l - 2 * c + r) : 0;
    double fy = fabs(u - 2 * c + d) > 1e-20 ? 0.5 * (u - d) / (u - 2 * c + d) : 0;
    double sx = px + fx, sy = py + fy;
    if (sx > N / 2) sx -= N;
    if (sy > N / 2) sy -= N;
    *dx = sx;
    *dy = sy;
    free(A);
    return 0;
}

int pg_rgb_measure(const PmImage *img, double shift[3][2])
{
    for (int c = 0; c < 3; c++) shift[c][0] = shift[c][1] = 0;
    if (img->nchan < 3) return -1;
    int w = img->w, h = img->h, n = w < h ? w : h;
    int ox = (w - n) / 2, oy = (h - n) / 2;
    float *g = malloc(sizeof(float) * (size_t)n * n), *o = malloc(sizeof(float) * (size_t)n * n);
    if (!g || !o) { free(g); free(o); return -1; }
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            float v = pm_plane(img, 1)[(size_t)(y + oy) * w + x + ox];
            g[(size_t)y * n + x] = v == v ? v : 0;
        }
    for (int c = 0; c < 3; c += 2) {
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++) {
                float v = pm_plane(img, c)[(size_t)(y + oy) * w + x + ox];
                o[(size_t)y * n + x] = v == v ? v : 0;
            }
        double dx, dy;
        if (!xcorr_shift(g, o, n, &dx, &dy) && fabs(dx) < n / 8.0 && fabs(dy) < n / 8.0) {
            shift[c][0] = dx;
            shift[c][1] = dy;
        }
    }
    free(g);
    free(o);
    return 0;
}

void pg_auto_wb(const PmImage *img, const double shift[3][2], double wb[3])
{
    wb[0] = wb[1] = wb[2] = 1;
    if (img->nchan < 3) return;
    size_t np = (size_t)img->w * img->h;
    float *L = malloc(sizeof(float) * np);
    if (!L) return;
    pg_luminance(img->data, img->w, img->h, 3, L);
    double bg = percentile(L, np, 0.05), top = percentile(L, np, 0.999);
    double t = bg + 0.5 * (top - bg), s[3] = { 0, 0, 0 }, b[3] = { 0, 0, 0 };
    size_t m = 0, mb = 0;
    for (size_t i = 0; i < np; i++) {
        if (L[i] != L[i]) continue;
        if (L[i] > t) { for (int c = 0; c < 3; c++) s[c] += pm_plane(img, c)[i]; m++; }
        else if (L[i] < bg + 0.02 * (top - bg)) { for (int c = 0; c < 3; c++) b[c] += pm_plane(img, c)[i]; mb++; }
    }
    (void)shift;
    free(L);
    if (!m) return;
    /* Sin el fondo de cada canal: lo que importa es el color del planeta sobre el cielo. */
    for (int c = 0; c < 3; c++) s[c] = s[c] / m - (mb ? b[c] / mb : 0);
    if (s[1] <= 0) return;
    for (int c = 0; c < 3; c++) wb[c] = s[c] > 0 ? s[1] / s[c] : 1;
}

double pg_planet_brightness(const char *planet)
{
    static const struct { const char *p; double t; } T[] = {
        { "Saturno", 0.68 }, { "Júpiter", 0.72 }, { "Marte", 0.80 }, { "Venus", 0.95 }, { "Mercurio", 0.85 },
        { "Urano", 0.70 }, { "Neptuno", 0.70 }, { "Luna", 0.90 }, { "Sol", 0.90 } };
    for (size_t i = 0; planet && i < sizeof T / sizeof T[0]; i++)
        if (!strcmp(planet, T[i].p)) return T[i].t;
    return 0.80;
}

void pg_auto_levels(const PmImage *norm, double target, double *black, double *white)
{
    if (target <= 0.05 || target > 1) target = 0.80;
    size_t np = (size_t)norm->w * norm->h;
    float *L = malloc(sizeof(float) * np);
    if (!L) { *black = 0; *white = 1; return; }
    pg_luminance(norm->data, norm->w, norm->h, norm->nchan, L);
    *black = percentile(L, np, 0.25);
    double top = percentile(L, np, 0.999);
    /* Si el «fondo» es brillante, el objeto llena la imagen (Sol, Luna): no hay cielo negro que llevar a 0,
     * y subir el negro hasta la fotósfera dejaría las manchas en negro puro. Negro en 0, lineal. */
    if (*black > 0.3 * top) *black = 0;
    *white = *black + (top - *black) / target;
    if (*white <= *black + 1e-3) *white = *black + 1e-3;
    free(L);
}

void pg_histogram(const PmImage *img, int n, unsigned *hst)
{
    memset(hst, 0, sizeof(unsigned) * (size_t)n);
    size_t np = (size_t)img->w * img->h;
    float *L = malloc(sizeof(float) * np);
    if (!L) return;
    pg_luminance(img->data, img->w, img->h, img->nchan, L);
    for (size_t i = 0; i < np; i++) {
        float v = L[i];
        if (v != v) continue;
        int k = (int)(v * n);
        hst[k < 0 ? 0 : k >= n ? n - 1 : k]++;
    }
    free(L);
}

/* ------------------------------------------------------------------ geometría */

static PmImage *rotate_flip(const PmImage *in, double deg, int fh, int fv)
{
    int w = in->w, h = in->h;
    PmImage *o = pm_image_new(w, h, in->nchan);
    if (!o) return NULL;
    double a = deg * M_PI / 180, ca = cos(a), sa = sin(a), cx = (w - 1) / 2.0, cy = (h - 1) / 2.0;
    size_t np = (size_t)w * h;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            double X = fh ? w - 1 - x : x, Y = fv ? h - 1 - y : y;
            /* antihorario en la pantalla (y hacia abajo): se muestrea con el giro inverso */
            double dx = X - cx, dy = Y - cy;
            double sx = cx + ca * dx - sa * dy, sy = cy + sa * dx + ca * dy;
            int x0 = (int)floor(sx), y0 = (int)floor(sy);
            double fx = sx - x0, fy = sy - y0;
            for (int c = 0; c < in->nchan; c++) {
                const float *p = pm_plane(in, c);
                double v = 0;
                if (x0 >= 0 && y0 >= 0 && x0 + 1 < w && y0 + 1 < h)
                    v = (1 - fx) * (1 - fy) * p[(size_t)y0 * w + x0] + fx * (1 - fy) * p[(size_t)y0 * w + x0 + 1] +
                        (1 - fx) * fy * p[(size_t)(y0 + 1) * w + x0] + fx * fy * p[(size_t)(y0 + 1) * w + x0 + 1];
                pm_plane(o, c)[(size_t)y * w + x] = (float)v;
            }
        }
    (void)np;
    return o;
}

/* ------------------------------------------------------------------ todo junto */

PmImage *pg_enhance_pre(const PmImage *stack, const PgEnhance *e)
{
    PmImage *img = pm_image_copy(stack);
    if (!img) return NULL;
    int nc = img->nchan;
    size_t np = (size_t)img->w * img->h;
    /* Normalizado: el percentil 99.95 de todos los canales pasa a 1; los NaN (fuera del cuadro), a 0. */
    double top = percentile(img->data, np * (size_t)nc, 0.9995);
    if (top <= 0) top = 1;
    for (size_t i = 0; i < np * (size_t)nc; i++) img->data[i] = img->data[i] == img->data[i] ? (float)(img->data[i] / top) : 0;
    if (nc >= 3)
        for (int c = 0; c < 3; c++) pg_shift_channel(img, c, e->shift[c][0], e->shift[c][1]);
    pg_wavelets(img, &e->wl, e->gain, e->denoise, e->wl_lum);
    pg_unsharp(img, e->usm_radius, e->usm_amount, e->usm_threshold, e->wl_lum);
    if (nc >= 3) {
        for (int c = 0; c < 3; c++) {
            float *p = pm_plane(img, c);
            for (size_t i = 0; i < np; i++) p[i] = (float)(p[i] * e->wb[c]);
        }
        if (e->saturation != 1) {
            float *r = pm_plane(img, 0), *g = pm_plane(img, 1), *b = pm_plane(img, 2);
            for (size_t i = 0; i < np; i++) {
                double L = 0.299 * r[i] + 0.587 * g[i] + 0.114 * b[i];
                r[i] = (float)(L + e->saturation * (r[i] - L));
                g[i] = (float)(L + e->saturation * (g[i] - L));
                b[i] = (float)(L + e->saturation * (b[i] - L));
            }
        }
    }
    return img;
}

PmImage *pg_enhance_apply(const PmImage *stack, const PgEnhance *e)
{
    PmImage *img = pg_enhance_pre(stack, e);
    if (!img) return NULL;
    size_t np = (size_t)img->w * img->h;
    int nc = img->nchan;
    double inv = 1.0 / fmax(e->white - e->black, 1e-6), ig = e->gamma > 0 ? 1.0 / e->gamma : 1;
    for (size_t i = 0; i < np * (size_t)nc; i++) {
        double t = (img->data[i] - e->black) * inv;
        t = t <= 0 ? 0 : t >= 1 ? 1 : pow(t, ig);
        t = (t - 0.5) * e->contrast + 0.5 + e->brightness;
        img->data[i] = (float)(t < 0 ? 0 : t > 1 ? 1 : t);
    }
    if (e->rotate != 0 || e->flip_h || e->flip_v) {
        PmImage *r = rotate_flip(img, e->rotate, e->flip_h, e->flip_v);
        if (r) { pm_image_free(img); img = r; }
    }
    return img;
}

/* ------------------------------------------------------------------ como texto */

void pg_enhance_to_text(const PgEnhance *e, char *out, size_t n)
{
    char sch[96] = "";
    if (e->wl.type == PG_WL_LINEAR) snprintf(sch, sizeof sch, "wls=1,%g,%g;", e->wl.first, e->wl.step);
    if (e->usm_amount > 0) {
        size_t l = strlen(sch);
        snprintf(sch + l, sizeof sch - l, "usm=%g,%g,%g;", e->usm_radius, e->usm_amount, e->usm_threshold);
    }
    snprintf(out, n,
             "%swl=%g,%g,%g,%g,%g,%g;dn=%g,%g,%g,%g,%g,%g;lum=%d;shr=%.3f,%.3f;shb=%.3f,%.3f;wb=%.4f,%.4f,%.4f;sat=%g;"
             "black=%.4f;white=%.4f;gamma=%g;bright=%g;contrast=%g;rot=%g;fh=%d;fv=%d",
             sch, e->gain[0], e->gain[1], e->gain[2], e->gain[3], e->gain[4], e->gain[5], e->denoise[0], e->denoise[1],
             e->denoise[2], e->denoise[3], e->denoise[4], e->denoise[5], e->wl_lum, e->shift[0][0], e->shift[0][1],
             e->shift[2][0], e->shift[2][1], e->wb[0], e->wb[1], e->wb[2], e->saturation, e->black, e->white, e->gamma,
             e->brightness, e->contrast, e->rotate, e->flip_h, e->flip_v);
}

static int nums(const char *s, double *v, int max)
{
    int n = 0;
    while (n < max) {
        char *end;
        double x = strtod(s, &end);
        if (end == s) break;
        v[n++] = x;
        s = end;
        if (*s != ',') break;
        s++;
    }
    return n;
}

int pg_enhance_from_text(PgEnhance *e, const char *s)
{
    int ok = 1;
    while (s && *s) {
        const char *eq = strchr(s, '='), *semi = strchr(s, ';');
        if (!eq || (semi && semi < eq)) { ok = 0; break; }
        char key[16];
        snprintf(key, sizeof key, "%.*s", (int)(eq - s), s);
        const char *v = eq + 1;
        double x[6];
        int n = nums(v, x, 6);
        if (!strcmp(key, "usm") && n == 3) { e->usm_radius = x[0]; e->usm_amount = x[1]; e->usm_threshold = x[2]; }
        else if (!strcmp(key, "wls") && n == 3) { e->wl.type = (int)x[0]; e->wl.first = x[1]; e->wl.step = x[2]; }
        else if (!strcmp(key, "wl")) for (int k = 0; k < n; k++) e->gain[k] = x[k];
        else if (!strcmp(key, "dn")) for (int k = 0; k < n; k++) e->denoise[k] = x[k];
        else if (!strcmp(key, "lum") && n) e->wl_lum = (int)x[0];
        else if (!strcmp(key, "shr") && n == 2) { e->shift[0][0] = x[0]; e->shift[0][1] = x[1]; }
        else if (!strcmp(key, "shb") && n == 2) { e->shift[2][0] = x[0]; e->shift[2][1] = x[1]; }
        else if (!strcmp(key, "wb") && n == 3) for (int k = 0; k < 3; k++) e->wb[k] = x[k];
        else if (!strcmp(key, "sat") && n) e->saturation = x[0];
        else if (!strcmp(key, "black") && n) e->black = x[0];
        else if (!strcmp(key, "white") && n) e->white = x[0];
        else if (!strcmp(key, "gamma") && n) e->gamma = x[0];
        else if (!strcmp(key, "bright") && n) e->brightness = x[0];
        else if (!strcmp(key, "contrast") && n) e->contrast = x[0];
        else if (!strcmp(key, "rot") && n) e->rotate = x[0];
        else if (!strcmp(key, "fh") && n) e->flip_h = (int)x[0];
        else if (!strcmp(key, "fv") && n) e->flip_v = (int)x[0];
        else ok = 0;
        s = semi ? semi + 1 : NULL;
    }
    return ok;
}

/* ------------------------------------------------------------------ la pista */

static double norm_scale(const PmImage *stack)
{
    double top = percentile(stack->data, (size_t)stack->w * stack->h * stack->nchan, 0.9995);
    return top > 0 ? 1.0 / top : 1.0;
}

/* Desviación de un arreglo dentro de la máscara. */
static double masked_std(const float *v, const unsigned char *m, size_t n)
{
    double s = 0, ss = 0;
    size_t k = 0;
    for (size_t i = 0; i < n; i++)
        if (m[i]) { s += v[i]; ss += (double)v[i] * v[i]; k++; }
    if (k < 2) return 0;
    s /= k;
    return sqrt(fmax(ss / k - s * s, 0));
}

/* Presupuesto de grano por capa (fracción del brillo del planeta) y topes de la ganancia total
 * (1 + g) por capa. Los topes salen de un Saturno real (80 mm f/15, SV205, 314 cuadros de 1256)
 * procesado en AutoStakkert y RegiStax, comparado capa por capa con el apilado de Planetographia al
 * mismo brillo: equivale a ganancias de ~3, ~1.8, ~0.5 y ~0.2 en las capas 1 a 4, y nada en las grandes.
 * Los avisos de grano (0,6 % amarillo, 1,2 % rojo por capa) dejan los finales del usuario de Saturno y
 * Júpiter (NexImage 5, capa 1 a ×9) en amarillo: «al límite», que es su criterio. */
static const double GRAIN_LAYER = 0.006;
static const double CAP[PG_WL_LAYERS] = { 4.0, 2.8, 1.6, 1.25, 1.05, 1.0 };

typedef struct {
    float *L, *N, *lay[PG_WL_LAYERS], *nlay[PG_WL_LAYERS];
    unsigned char *mask;
    size_t np;
    double B;
} Measure;

static void measure_free(Measure *m)
{
    free(m->L); free(m->N); free(m->mask);
    for (int k = 0; k < PG_WL_LAYERS; k++) { free(m->lay[k]); free(m->nlay[k]); }
}

static int measure(const PmImage *stack, const PmImage *noise, const PgWlScheme *wls, Measure *m)
{
    memset(m, 0, sizeof *m);
    int w = stack->w, h = stack->h;
    m->np = (size_t)w * h;
    double sc = norm_scale(stack);
    m->L = malloc(sizeof(float) * m->np);
    m->N = malloc(sizeof(float) * m->np);
    m->mask = calloc(m->np, 1);
    for (int k = 0; k < PG_WL_LAYERS; k++) { m->lay[k] = malloc(sizeof(float) * m->np); m->nlay[k] = malloc(sizeof(float) * m->np); }
    if (!m->L || !m->N || !m->mask || !m->lay[5] || !m->nlay[5]) { measure_free(m); return -1; }
    pg_luminance(stack->data, w, h, stack->nchan, m->L);
    double mx = 0;
    for (size_t i = 0; i < m->np; i++) {
        m->L[i] = m->L[i] == m->L[i] ? (float)(m->L[i] * sc) : 0;
        if (m->L[i] > mx) mx = m->L[i];
        m->N[i] = noise && noise->w == w && noise->h == h ? (float)(noise->data[i] * sc) : 0;
    }
    /* El planeta: más de un cuarto del máximo, sin el borde (el limbo es detalle, no ruido). */
    size_t cnt = 0;
    double sB = 0;
    for (int y = 2; y < h - 2; y++)
        for (int x = 2; x < w - 2; x++) {
            size_t i = (size_t)y * w + x;
            int in = 1;
            for (int d = -2; d <= 2 && in; d++)
                if (m->L[i + d] <= 0.25 * mx || m->L[i + (ptrdiff_t)d * w] <= 0.25 * mx) in = 0;
            if (in) { m->mask[i] = 1; cnt++; sB += m->L[i]; }
        }
    if (cnt < 20) { measure_free(m); return -1; }
    m->B = sB / cnt;
    wl_split(m->L, w, h, wls, m->lay, NULL);
    wl_split(m->N, w, h, wls, m->nlay, NULL);
    return 0;
}

/* Respuesta de la capa k a la frecuencia f (ciclos/px), sobre un eje. */
static void layer_response(const PgWlScheme *sc, double f, double *L)
{
    if (sc && sc->type == PG_WL_LINEAR) {
        double T0 = 1;
        for (int k = 0; k < PG_WL_LAYERS; k++) {
            double sg = lin_sigma(sc, k), T = exp(-2 * M_PI * M_PI * sg * sg * f * f);
            L[k] = T0 - T;
            T0 = T;
        }
        return;
    }
    double C = 1;
    for (int k = 0; k < PG_WL_LAYERS; k++) {
        double hh = (1 + cos(2 * M_PI * f * (1 << k))) / 2;
        double Cn = C * hh * hh;
        L[k] = C - Cn;
        C = Cn;
    }
}

static double mtf_circ(double nu)
{
    if (nu >= 1) return 0;
    if (nu <= 0) return 1;
    return 2 / M_PI * (acos(nu) - nu * sqrt(1 - nu * nu));
}

/* Lo que el telescopio le hace a cada capa: fracción más allá del corte, MTF media y el realce que la
 * compensa (inverso de la MTF, con tope ×3 y descontada la parte que está más allá del corte). */
static void optics_layers(const PgOptics *o, const PgWlScheme *sc, double cap, PgWaveletHint *h)
{
    double F = o->focal_mm / o->aperture_mm;
    double fc = o->pixel_um / (o->lambda_um * F);   /* ciclos por píxel */
    h->have_optics = 1;
    h->cutoff_px = 1 / fc;
    h->cutoff_arcsec = h->cutoff_px * 206.264806 * o->pixel_um / o->focal_mm;
    h->oversampling = (o->lambda_um * F / 2) / o->pixel_um;
    double e_all[PG_WL_LAYERS] = { 0 }, e_out[PG_WL_LAYERS] = { 0 }, m_in[PG_WL_LAYERS] = { 0 }, e_in[PG_WL_LAYERS] = { 0 };
    for (int i = 1; i <= 500; i++) {
        double f = 0.5 * i / 500, L[PG_WL_LAYERS];
        layer_response(sc, f, L);
        double m = mtf_circ(f / fc);
        for (int k = 0; k < PG_WL_LAYERS; k++) {
            double e = L[k] * L[k] * f;   /* en 2D, el anillo de frecuencia f pesa ∝ f */
            e_all[k] += e;
            if (f > fc) e_out[k] += e;
            else { e_in[k] += e; m_in[k] += e * m; }
        }
    }
    for (int k = 0; k < PG_WL_LAYERS; k++) {
        h->beyond[k] = e_all[k] > 0 ? e_out[k] / e_all[k] : 0;
        h->mtf[k] = e_in[k] > 0 ? m_in[k] / e_in[k] : 0;
        double inv = 1 / fmax(h->mtf[k], 1.0 / cap);
        double g = (inv - 1) * (1 - h->beyond[k]);
        if (h->beyond[k] > 0.7) g = 0;
        h->optics_gain[k] = g;
    }
}

/* Cuánto baja el ruido blanco de una capa a otra con este esquema (relativo a la capa 1): para estimar el
 * ruido cuando no hay medio apilado. */
static void white_noise_ratio(const PgWlScheme *sc, double *r)
{
    int n = 96;
    size_t np = (size_t)n * n;
    float *img = malloc(sizeof(float) * np), *lay[PG_WL_LAYERS];
    unsigned char *mk = malloc(np);
    int ok = img && mk;
    for (int k = 0; k < PG_WL_LAYERS; k++) { lay[k] = malloc(sizeof(float) * np); if (!lay[k]) ok = 0; }
    for (int k = 0; k < PG_WL_LAYERS; k++) r[k] = 1.0 / pow(2.0, k);
    if (ok) {
        unsigned st = 12345;
        for (size_t i = 0; i < np; i++) {
            double u = 0;
            for (int j = 0; j < 12; j++) { st = st * 1103515245u + 12345u; u += (st >> 8) / 16777216.0; }
            img[i] = (float)(u - 6);
            int x = (int)(i % n), y = (int)(i / n);
            mk[i] = x > 20 && x < n - 20 && y > 20 && y < n - 20;
        }
        if (!wl_split(img, n, n, sc, lay, NULL)) {
            double s0 = masked_std(lay[0], mk, np);
            for (int k = 0; k < PG_WL_LAYERS && s0 > 0; k++) r[k] = masked_std(lay[k], mk, np) / s0;
        }
    }
    for (int k = 0; k < PG_WL_LAYERS; k++) free(lay[k]);
    free(img); free(mk);
}

static int edge_metrics(const PmImage *stack, const PgEnhance *e, const Measure *m, double *halo, double *rimv);

/* Presupuestos de la pista «al límite»: calibrados con los finales de RegiStax del usuario, que llegan a
 * ~0,8–1 % de grano por capa y ~1,3 % en total sin artefactos que él vea. */
static const double GRAIN_BOLD = 0.014, GRAIN_BOLD_TOTAL = 0.019;

int pg_wavelet_hint(const PmImage *stack, const PmImage *noise, const PgOptics *optics, const PgWlScheme *sc, int bold,
                    PgWaveletHint *h)
{
    memset(h, 0, sizeof *h);
    Measure m;
    if (measure(stack, noise, sc, &m)) return -1;
    h->brightness = m.B;
    h->have_noise = noise != NULL;
    for (int k = 0; k < PG_WL_LAYERS; k++) {
        double tot = masked_std(m.lay[k], m.mask, m.np);
        double n = masked_std(m.nlay[k], m.mask, m.np);
        if (!noise) n = 0;
        h->noise[k] = n;
        h->signal[k] = sqrt(fmax(tot * tot - n * n, 0));
        h->snr[k] = n > 0 ? h->signal[k] / n : 99;
    }
    if (!noise) {
        /* Sin medio apilado: el ruido de la capa 1 es casi todo lo que tiene; las demás, a escala de lo
         * que el esquema le hace al ruido blanco. */
        double n1 = masked_std(m.lay[0], m.mask, m.np) * 0.7, r[PG_WL_LAYERS];
        white_noise_ratio(sc, r);
        for (int k = 0; k < PG_WL_LAYERS; k++) {
            h->noise[k] = n1 * r[k];
            h->signal[k] = sqrt(fmax(pow(masked_std(m.lay[k], m.mask, m.np), 2) - h->noise[k] * h->noise[k], 0));
            h->snr[k] = h->noise[k] > 0 ? h->signal[k] / h->noise[k] : 99;
        }
    }
    int opt = optics && optics->aperture_mm > 0 && optics->focal_mm > 0 && optics->pixel_um > 0 && optics->lambda_um > 0;
    if (opt) optics_layers(optics, sc, bold ? 8 : 3, h);
    h->usm_radius = 1.5;
    h->usm_amount = bold ? 1.2 : 0.6;
    int lin = sc && sc->type == PG_WL_LINEAR;
    double t2 = 0;
    for (int k = 0; k < PG_WL_LAYERS; k++) {
        int beyond = opt && h->beyond[k] > 0.7;
        if (!bold) {
            /* Prudente: hasta dónde se puede subir sin que se vea el grano, y hasta lo que la difracción atenuó. */
            double F = h->noise[k] > 0 ? GRAIN_LAYER * m.B / h->noise[k] : 1e9;
            double top = opt ? 1 + h->optics_gain[k] : lin ? 2.5 : CAP[k];
            if (F > top) F = top;
            if (F < 1) F = 1;
            /* Una capa sin detalle (S/R < 1) no se realza: solo subiría ruido. */
            if (h->snr[k] < 1) F = 1;
            h->gain[k] = floor((F - 1) * 10 + 0.5) / 10;
            if (beyond) h->denoise[k] = 1.5;   /* más allá del telescopio: solo ruido */
            else h->denoise[k] = h->gain[k] > 0 && h->snr[k] < 4 ? (k == 0 ? 1.0 : 0.5) : 0;
            continue;
        }
        /* Al límite: quitar ruido donde la señal es pobre (deja pasar lo fuerte: bordes, bandas) y subir
         * hasta el presupuesto de grano con lo que queda; la difracción da el tope (×6 de lo atenuado), y
         * la capa más allá del corte se realza solo con quitar ruido fuerte (su parte dentro del corte es
         * la más atenuada de todas). */
        double dn = beyond ? 1.0 : h->snr[k] < 4 ? 1.0 : h->snr[k] < 10 ? 0.5 : 0;
        double nk = h->noise[k] * fmax(0.15, 1 - 0.6 * dn);
        double F = nk > 0 ? GRAIN_BOLD * m.B / nk : 1e9;
        /* Más allá del corte, lo que queda de la capa dentro del corte es lo más atenuado de todo; se
         * devuelve en proporción a cuánto de la capa cae ahí (con el 11 % de la NexImage a f/15, ×7;
         * con el 1,4 % de la SV205, ×3,5: lo que hace el usuario a mano). */
        double top = !opt ? (lin ? 6 : CAP[k] * 2)
                   : beyond ? 1 + (1 / fmax(h->mtf[k], 0.02) - 1) * 4 * sqrt(1 - h->beyond[k])
                   : 1 + h->optics_gain[k] * (h->beyond[k] > 0.02 ? 1.25 : 1);
        /* (la capa que toca el corte: ahí el seeing residual y el apilado atenúan más que la difracción sola) */
        if (F > top) F = top;
        if (F < 1) F = 1;
        if (h->snr[k] < 0.5) F = 1;
        h->gain[k] = F - 1;
        h->denoise[k] = h->gain[k] > 0 || beyond ? dn : 0;
        double gk = F * nk / fmax(m.B, 1e-9);
        t2 += gk * gk;
    }
    if (bold) {
        /* Grano total: si se pasa, se baja todo en proporción. */
        double t = sqrt(t2), sc2 = t > GRAIN_BOLD_TOTAL ? GRAIN_BOLD_TOTAL / t : 1;
        for (int k = 0; k < PG_WL_LAYERS; k++) h->gain[k] *= sc2;
        /* Bordes: si el limbo (o el borde de los anillos) se pone brillante o aparece halo, se baja
         * hasta que quede justo antes del rojo de los controles: «hasta antes de ver artefactos». */
        PgEnhance e, e0;
        pg_enhance_default(&e);
        if (sc) e.wl = *sc;
        e0 = e;
        double h0, r0;
        if (!edge_metrics(stack, &e0, &m, &h0, &r0))
            for (int it = 0; it < 10; it++) {
                for (int k = 0; k < PG_WL_LAYERS; k++) { e.gain[k] = h->gain[k]; e.denoise[k] = h->denoise[k]; }
                double h1, r1;
                if (edge_metrics(stack, &e, &m, &h1, &r1)) break;
                if (h1 - h0 <= 3.8 && r1 - r0 <= 15.5) break;
                for (int k = 0; k < PG_WL_LAYERS; k++) h->gain[k] *= 0.85;
            }
        for (int k = 0; k < PG_WL_LAYERS; k++) h->gain[k] = floor(h->gain[k] * 10 + 0.5) / 10;
    }
    measure_free(&m);
    return 0;
}

/* Hundimiento junto al borde (halo oscuro, en % de la escala de la imagen final) y exceso del borde
 * sobre el interior (%). Se mide en la imagen final, sin girar: un halo que cae por debajo de un fondo
 * que ya es negro no se ve, uno que cae sobre un fondo gris sí. */
static int edge_metrics(const PmImage *stack, const PgEnhance *e, const Measure *m, double *halo, double *rimv)
{
    int w = stack->w, hh = stack->h;
    PgEnhance g = *e;
    g.rotate = 0;
    g.flip_h = g.flip_v = 0;
    PmImage *pre = pg_enhance_apply(stack, &g);
    if (!pre) return -1;
    float *L = malloc(sizeof(float) * m->np), *v = malloc(sizeof(float) * m->np);
    unsigned char *ring = calloc(m->np, 1), *inside = calloc(m->np, 1);
    int r = -1;
    if (L && v && ring && inside) {
        pg_luminance(pre->data, w, hh, pre->nchan, L);
        double mx = 0;
        for (size_t i = 0; i < m->np; i++) if (m->L[i] > mx) mx = m->L[i];
        /* Afuera: el fondo conectado con el borde de la imagen (no cuentan los huecos encerrados, como
         * el espacio entre el globo y los anillos de Saturno, que realzado se oscurece con razón). */
        unsigned char *out = calloc(m->np, 1);
        int *stack_ = malloc(sizeof(int) * m->np);
        size_t sp = 0;
        if (out && stack_) {
            for (int y = 0; y < hh; y++)
                for (int x = 0; x < w; x++)
                    if ((x == 0 || y == 0 || x == w - 1 || y == hh - 1) && m->L[(size_t)y * w + x] <= 0.1 * mx) {
                        out[(size_t)y * w + x] = 1;
                        stack_[sp++] = y * w + x;
                    }
            while (sp) {
                int i = stack_[--sp], x = i % w, y = i / w;
                const int nb4[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
                for (int k = 0; k < 4; k++) {
                    int xx = x + nb4[k][0], yy = y + nb4[k][1];
                    if (xx < 0 || yy < 0 || xx >= w || yy >= hh) continue;
                    size_t j = (size_t)yy * w + xx;
                    if (!out[j] && m->L[j] <= 0.1 * mx) { out[j] = 1; stack_[sp++] = (int)j; }
                }
            }
        }
        free(stack_);
        /* el disco original sobre el 10 %; el anillo: hasta 6 px afuera; el borde: hasta 4 px adentro */
        for (int y = 0; y < hh; y++)
            for (int x = 0; x < w; x++) {
                size_t i = (size_t)y * w + x;
                int on = m->L[i] > 0.1 * mx, near_out = 0, near_in = 0;
                for (int dy = -6; dy <= 6 && !near_out && !near_in; dy++)
                    for (int dx = -6; dx <= 6; dx++) {
                        int xx = x + dx, yy = y + dy;
                        if (xx < 0 || yy < 0 || xx >= w || yy >= hh) continue;
                        int o = m->L[(size_t)yy * w + xx] > 0.1 * mx;
                        if (!on && o) { near_out = 1; break; }
                        if (on && !o && abs(dx) <= 4 && abs(dy) <= 4) { near_in = 1; break; }
                    }
                ring[i] = (unsigned char)(near_out && (!out || out[i]));
                inside[i] = (unsigned char)near_in;
            }
        size_t nb = 0, nr = 0, ni = 0, nc = 0;
        for (size_t i = 0; i < m->np; i++) if (!ring[i] && m->L[i] < 0.1 * mx && (!out || out[i])) v[nb++] = L[i];
        free(out);
        qsort(v, nb, sizeof(float), cmpf);
        double bg = nb ? v[nb / 2] : 0;
        for (size_t i = 0; i < m->np; i++) if (ring[i]) v[nr++] = L[i];
        qsort(v, nr, sizeof(float), cmpf);
        double low = nr ? v[(size_t)(0.05 * (nr - 1))] : bg;
        *halo = (bg - low) * 100;
        for (size_t i = 0; i < m->np; i++) if (inside[i]) v[ni++] = L[i];
        qsort(v, ni, sizeof(float), cmpf);
        double rim = ni ? v[(size_t)(0.98 * (ni - 1))] : 0;
        for (size_t i = 0; i < m->np; i++) if (m->mask[i] && !inside[i]) v[nc++] = L[i];
        qsort(v, nc, sizeof(float), cmpf);
        double core = nc ? v[(size_t)(0.98 * (nc - 1))] : 0;
        *rimv = core > 0 ? (rim / core - 1) * 100 : 0;
        r = 0;
    }
    free(L); free(v); free(ring); free(inside);
    pm_image_free(pre);
    return r;
}

void pg_enhance_check(const PmImage *stack, const PmImage *noise, const PgOptics *optics, const PgEnhance *e, PgCheck *c)
{
    memset(c, 0, sizeof *c);
    Measure m;
    if (measure(stack, noise, &e->wl, &m)) return;
    PgWaveletHint h;
    pg_wavelet_hint(stack, noise, optics, &e->wl, PG_HINT_SAFE, &h);
    double g2 = 0;
    for (int k = 0; k < PG_WL_LAYERS; k++) {
        double F = 1 + e->gain[k];
        /* el umbral de ruido saca aproximadamente denoise·σ de cada coeficiente */
        double nk = h.noise[k] * fmax(0.15, 1 - 0.6 * e->denoise[k]);
        double gk = F * nk / fmax(m.B, 1e-9) * 100;
        c->layer_grain[k] = gk;
        g2 += gk * gk;
        int lv = gk > 1.8 ? 2 : gk > 0.7 ? 1 : 0;
        if (h.have_optics) {
            /* Más realce que lo que el telescopio atenuó: anillos y bordes falsos. Realzar una capa
             * que está más allá del corte: no hay detalle, solo ruido. */
            double over = (1 + e->gain[k]) / (1 + h.optics_gain[k]);
            if (h.beyond[k] > 0.7) {
                /* Más allá del corte no hay detalle nuevo: realzarla da nitidez aparente y grano. Aviso,
                 * no error: el límite lo pone el grano (calibrado con los finales de RegiStax del usuario,
                 * que llevan esa capa a ×3–×9 sin artefactos visibles). */
                if (e->gain[k] > 0.5 && lv < 1) lv = 1;
            } else if (over > 2.2) lv = 2;
            else if (over > 1.5 && lv < 1) lv = 1;
        } else if (k >= 3 && e->gain[k] > 1.0) lv = 2;
        else if (k >= 3 && e->gain[k] > 0.4 && lv < 1) lv = 1;
        c->level[k] = lv;
        if (lv > c->overall) c->overall = lv;
    }
    c->grain = sqrt(g2);
    if (c->grain > 2.2) c->overall = 2;
    else if (c->grain > 1.0 && c->overall < 1) c->overall = 1;
    /* Halo y borde, comparados con la misma receta sin wavelets (el planeta tiene bordes propios: el
     * oscurecimiento al limbo, la sombra de los anillos de Saturno). */
    PgEnhance e0 = *e;
    memset(e0.gain, 0, sizeof e0.gain);
    memset(e0.denoise, 0, sizeof e0.denoise);
    double h1, r1, h0, r0;
    if (!edge_metrics(stack, e, &m, &h1, &r1) && !edge_metrics(stack, &e0, &m, &h0, &r0)) {
        c->halo = h1 - h0;
        c->rim = r1 - r0;
        if (c->halo > 4 || c->rim > 16) c->overall = 2;
        else if ((c->halo > 2 || c->rim > 12) && c->overall < 1) c->overall = 1;
    }
    int w = stack->w, hh = stack->h;
    /* Quemado: en la imagen final. */
    PmImage *fin = pg_enhance_apply(stack, e);
    if (fin) {
        float *L = malloc(sizeof(float) * m.np);
        if (L && fin->w == w && fin->h == hh) {
            pg_luminance(fin->data, w, hh, fin->nchan, L);
            size_t in = 0, hot = 0;
            for (size_t i = 0; i < m.np; i++)
                if (m.mask[i]) { in++; if (L[i] >= 0.995) hot++; }
            c->clip = in ? 100.0 * hot / in : 0;
            if (c->clip > 3) c->overall = 2;
            else if (c->clip > 0.5 && c->overall < 1) c->overall = 1;
        }
        free(L);
        pm_image_free(fin);
    }
    measure_free(&m);
}

/* ------------------------------------------------------------------ dispersión atmosférica */

static double air_n1(double lambda_um, double p_hpa, double t_c)
{
    double s2 = 1 / (lambda_um * lambda_um);
    double n1 = (8342.54 + 2406147 / (130 - s2) + 15998 / (38.9 - s2)) * 1e-8;
    return n1 * (p_hpa / 1013.25) * (288.15 / (273.15 + t_c));
}

double pg_dispersion(double alt_deg, double lambda1, double lambda2, double p_hpa, double t_c)
{
    if (alt_deg <= 0.5 || alt_deg >= 90) return alt_deg >= 90 ? 0 : -1;
    double z = (90 - alt_deg) * M_PI / 180;
    return fabs(air_n1(lambda1, p_hpa, t_c) - air_n1(lambda2, p_hpa, t_c)) * tan(z) * 206264.806;
}

double pg_dispersion_altitude(double sep_arcsec, double p_hpa, double t_c)
{
    double k = fabs(air_n1(PG_LAMBDA_B, p_hpa, t_c) - air_n1(PG_LAMBDA_R, p_hpa, t_c)) * 206264.806;
    if (sep_arcsec <= 0 || k <= 0) return -1;
    return 90 - atan(sep_arcsec / k) * 180 / M_PI;
}
