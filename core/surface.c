/* Planetographia — apilado de superficie con puntos de alineado. GPL v3 o posterior. */
#include "surface.h"
#include "fft.h"
#include "gettext.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

void pg_surface_free(PgSurface *s)
{
    free(s->q);
    free(s->flat);
    free(s->cflat);
    free(s->dust);
    memset(s, 0, sizeof *s);
}

void pg_surface_cell(const PgSurface *s, int t, int *x, int *y)
{
    *x = (t % s->ntx) * s->step;
    *y = (t / s->ntx) * s->step;
}

void pg_surface_ap(const PgSurface *s, int c, int *x, int *y)
{
    *x = s->cstep / 2 + (c % s->ncx) * s->cstep;
    *y = s->cstep / 2 + (c / s->ncx) * s->cstep;
}

/* Promedio de 2×2: w/2 × h/2. */
static void down2(const float *a, int w, int h, float *o)
{
    int W = w / 2, H = h / 2;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            const float *p = a + (size_t)(2 * y) * w + 2 * x;
            o[(size_t)y * W + x] = 0.25f * (p[0] + p[1] + p[w] + p[w + 1]);
        }
}

/* Ventana n×n de img (W×H) que empieza en (x0, y0); lo de afuera, NaN. */
static void window(const float *img, int W, int H, int x0, int y0, int n, float *o)
{
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            int X = x0 + x, Y = y0 + y;
            o[(size_t)y * n + x] = X >= 0 && Y >= 0 && X < W && Y < H ? img[(size_t)Y * W + X] : NAN;
        }
}

/* Nitidez de un rectángulo (centro cx, cy y medio lado r) de una imagen reducida: energía del gradiente
 * sobre el brillo², así no depende de que pase una nube fina. */
static double cell_q(const float *a, int W, int H, double cx, double cy, int r, double *mean)
{
    int x0 = (int)floor(cx - r), y0 = (int)floor(cy - r), x1 = x0 + 2 * r, y1 = y0 + 2 * r;
    if (x0 < 1) x0 = 1;
    if (y0 < 1) y0 = 1;
    if (x1 > W - 1) x1 = W - 1;
    if (y1 > H - 1) y1 = H - 1;
    double s = 0, m = 0;
    size_t n = 0;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            const float *c = a + (size_t)y * W + x;
            double gx = c[1] - c[-1], gy = c[W] - c[-W];
            s += gx * gx + gy * gy;
            m += c[0];
            n++;
        }
    if (!n) { if (mean) *mean = 0; return 0; }
    m /= n;
    if (mean) *mean = m;
    return m > 1e-9 ? s / n / (m * m) : 0;
}

static int cmp_float_asc(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

static int pow2_ge(int v)
{
    int n = 1;
    while (n < v) n *= 2;
    return n;
}

static float bilin(const float *a, int W, int H, double x, double y)
{
    int x0 = (int)floor(x), y0 = (int)floor(y);
    double fx = x - x0, fy = y - y0;
    if (x0 < 0 || y0 < 0 || x0 + 1 >= W || y0 + 1 >= H) return NAN;
    const float *p = a + (size_t)y0 * W + x0;
    return (float)((1 - fy) * ((1 - fx) * p[0] + fx * p[1]) + fy * ((1 - fx) * p[W] + fx * p[W + 1]));
}

/* Lucas-Kanade: afina (sx, sy) para que frame(x + s) ≈ ref(x) en un cuadrado de lado n centrado en (cx, cy)
 * (coordenadas de la referencia), a resolución completa. Devuelve 0 si convergió. */
static int lk_refine(const float *ref, const float *fr, int W, int H, int cx, int cy, int n, double *sx, double *sy)
{
    int r = n / 2;
    if (cx - r < 1 || cy - r < 1 || cx + r >= W - 1 || cy + r >= H - 1) return -1;
    for (int it = 0; it < 3; it++) {
        double a = 0, b = 0, c = 0, ex = 0, ey = 0, mr = 0, mf = 0;
        size_t k = 0;
        for (int y = cy - r; y < cy + r; y++)
            for (int x = cx - r; x < cx + r; x++) {
                float f = bilin(fr, W, H, x + *sx, y + *sy);
                if (f != f) return -1;
                mr += ref[(size_t)y * W + x];
                mf += f;
                k++;
            }
        double g = mf > 0 ? mr / mf : 1;   /* el mismo brillo medio */
        for (int y = cy - r; y < cy + r; y++)
            for (int x = cx - r; x < cx + r; x++) {
                const float *p = ref + (size_t)y * W + x;
                double gx = 0.5 * (p[1] - p[-1]), gy = 0.5 * (p[W] - p[-W]);
                double e = g * bilin(fr, W, H, x + *sx, y + *sy) - p[0];
                a += gx * gx; b += gx * gy; c += gy * gy;
                ex += gx * e; ey += gy * e;
            }
        double det = a * c - b * b;
        if (det <= 1e-12 * (a + c) * (a + c) || k == 0) return -1;
        double dx = -(c * ex - b * ey) / det, dy = -(a * ey - b * ex) / det;
        if (fabs(dx) > 3 || fabs(dy) > 3) return -1;
        *sx += dx;
        *sy += dy;
        if (fabs(dx) < 0.01 && fabs(dy) < 0.01) break;
    }
    return 0;
}

/* Suavizado binomial 1-2-1 en x e y (σ ≈ 0,7 px), dos veces: borra el polvo del sensor y el ruido, que si
 * no atraen la correlación a «corrimiento cero» (el polvo no se mueve con el Sol). */
static void blur2(float *a, int w, int h, float *t)
{
    for (int it = 0; it < 2; it++) {
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const float *p = a + (size_t)y * w;
                int xl = x > 0 ? x - 1 : 0, xr = x < w - 1 ? x + 1 : w - 1;
                t[(size_t)y * w + x] = 0.25f * (p[xl] + 2 * p[x] + p[xr]);
            }
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int yu = y > 0 ? y - 1 : 0, yd = y < h - 1 ? y + 1 : h - 1;
                a[(size_t)y * w + x] = 0.25f * (t[(size_t)yu * w + x] + 2 * t[(size_t)y * w + x] + t[(size_t)yd * w + x]);
            }
    }
}

/* Correlación de fase de dos imágenes enteras (w×h), rellenadas a un cuadrado potencia de 2 con los bordes
 * apagados: el corrimiento d con b(x) ≈ a(x − d), buscado solo a menos de r de (cx, cy) (r ≤ 0: en todo).
 * Para corrimientos grandes (el Sol que se va del campo sin seguimiento). 0 o −1. */
static int phase_rect(const float *a, const float *b, int w, int h, double cx, double cy, double r, double *dx,
                      double *dy, double *pk)
{
    int N = 1;
    while (N < w || N < h) N *= 2;
    size_t NN = (size_t)N * N;
    float *A = calloc(2 * NN, sizeof(float)), *B = calloc(2 * NN, sizeof(float));
    if (!A || !B) { free(A); free(B); return -1; }
    double ma = 0, mb = 0;
    for (size_t k = 0; k < (size_t)w * h; k++) { ma += a[k]; mb += b[k]; }
    ma /= (double)w * h;
    mb /= (double)w * h;
    for (int y = 0; y < h; y++) {
        double ty = y < h / 8 ? sin(M_PI / 2 * y / (h / 8.0)) : y > h - 1 - h / 8 ? sin(M_PI / 2 * (h - 1 - y) / (h / 8.0)) : 1;
        for (int x = 0; x < w; x++) {
            double tx = x < w / 8 ? sin(M_PI / 2 * x / (w / 8.0)) : x > w - 1 - w / 8 ? sin(M_PI / 2 * (w - 1 - x) / (w / 8.0)) : 1;
            double t = tx * tx * ty * ty;
            A[2 * ((size_t)y * N + x)] = (float)((a[(size_t)y * w + x] - ma) * t);
            B[2 * ((size_t)y * N + x)] = (float)((b[(size_t)y * w + x] - mb) * t);
        }
    }
    if (pm_fft2d(A, N, N, 0) || pm_fft2d(B, N, N, 0)) { free(A); free(B); return -1; }
    for (size_t k = 0; k < NN; k++) {
        double ar = A[2 * k], ai = A[2 * k + 1], br = B[2 * k], bi = B[2 * k + 1];
        double re = br * ar + bi * ai, im = bi * ar - br * ai, m = sqrt(re * re + im * im);
        double sc = m > 1e-12 ? 1.0 / pow(m, 0.7) : 0;
        A[2 * k] = (float)(re * sc);
        A[2 * k + 1] = (float)(im * sc);
    }
    free(B);
    if (pm_fft2d(A, N, N, 1)) { free(A); return -1; }
    double bv = -1e30;
    int px = 0, py = 0;
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            int sx = x > N / 2 ? x - N : x, sy = y > N / 2 ? y - N : y;
            if (r > 0 && (fabs(sx - cx) > r || fabs(sy - cy) > r)) continue;
            double v = A[2 * ((size_t)y * N + x)];
            if (v > bv) { bv = v; px = x; py = y; }
        }
    #define AT(x, y) A[2 * ((size_t)((((y) % N) + N) % N) * N + (size_t)((((x) % N) + N) % N))]
    double c = AT(px, py), l = AT(px - 1, py), rr = AT(px + 1, py), u = AT(px, py - 1), d = AT(px, py + 1);
    #undef AT
    double fx = 0, fy = 0, den = l - 2 * c + rr;
    if (fabs(den) > 1e-20) fx = 0.5 * (l - rr) / den;
    den = u - 2 * c + d;
    if (fabs(den) > 1e-20) fy = 0.5 * (u - d) / den;
    fx = fx > 0.5 ? 0.5 : fx < -0.5 ? -0.5 : fx;
    fy = fy > 0.5 ? 0.5 : fy < -0.5 ? -0.5 : fy;
    *dx = (px > N / 2 ? px - N : px) + fx;
    *dy = (py > N / 2 ? py - N : py) + fy;
    double s1 = 0, s2 = 0;
    size_t m = 0;
    for (size_t k = 0; k < NN; k += 7) { double v = A[2 * k]; s1 += v; s2 += v * v; m++; }
    double mean = s1 / m, sd = sqrt(fmax(s2 / m - mean * mean, 1e-30));
    if (pk) *pk = (bv - mean) / sd;
    free(A);
    return 0;
}

static int frame_luminance(PgVideo *v, int i, const float *dust, float *frame, float *lum, char *msg, size_t msglen)
{
    if (pg_video_read(v, i, frame, msg, msglen)) return -1;
    int w = pg_video_width(v), h = pg_video_height(v), nch = pg_video_channels(v);
    size_t np = (size_t)w * h;
    if (dust)
        for (int c = 0; c < nch; c++)
            for (size_t k = 0; k < np; k++) frame[c * np + k] /= dust[k];
    pg_luminance(frame, w, h, nch, lum);
    return 0;
}

/* Gaussiana separable sobre una imagen grande (σ en px). */
static void gauss_big(float *a, int w, int h, double sg, float *t)
{
    int R = (int)ceil(3 * sg);
    double K[64], s = 0;
    if (R > 31) R = 31;
    for (int k = -R; k <= R; k++) { K[k + R] = exp(-0.5 * k * k / (sg * sg)); s += K[k + R]; }
    for (int k = 0; k <= 2 * R; k++) K[k] /= s;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            double acc = 0;
            for (int k = -R; k <= R; k++) { int xx = x + k < 0 ? 0 : x + k >= w ? w - 1 : x + k; acc += K[k + R] * a[(size_t)y * w + xx]; }
            t[(size_t)y * w + x] = (float)acc;
        }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            double acc = 0;
            for (int k = -R; k <= R; k++) { int yy = y + k < 0 ? 0 : y + k >= h ? h - 1 : y + k; acc += K[k + R] * t[(size_t)yy * w + x]; }
            a[(size_t)y * w + x] = (float)acc;
        }
}

/* El polvo del sensor: el promedio de hasta 48 cuadros repartidos (cada uno llevado a su brillo mediano)
 * sobre su versión suavizada. Como el Sol se mueve, el promedio deja lisa la superficie y quedan las motas
 * del polvo y los defectos fijos; donde casi no hubo luz, 1. */
static float *dust_map(PgVideo *v, int first, int last, PgProgress cb, void *cbd, char *msg, size_t msglen)
{
    int w = pg_video_width(v), h = pg_video_height(v), nch = pg_video_channels(v);
    size_t np = (size_t)w * h;
    int m = last - first + 1, ns = m < 48 ? m : 48;
    float *frame = malloc(sizeof(float) * np * nch), *lum = malloc(sizeof(float) * np);
    float *F = calloc(np, sizeof(float)), *B = malloc(sizeof(float) * np), *t = malloc(sizeof(float) * np);
    float *smp = malloc(sizeof(float) * (np / 97 + 2));
    if (!frame || !lum || !F || !B || !t || !smp) { free(frame); free(lum); free(F); free(B); free(t); free(smp); return NULL; }
    int ok = 0;
    for (int k = 0; k < ns; k++) {
        int i = first + (int)((double)k * (m - 1) / (ns > 1 ? ns - 1 : 1));
        if (cb && cb(k, ns, _("Midiendo el polvo del sensor…"), cbd)) break;
        if (frame_luminance(v, i, NULL, frame, lum, msg, msglen)) break;
        size_t c = 0;
        for (size_t q = 0; q < np; q += 97) smp[c++] = lum[q];
        qsort(smp, c, sizeof(float), cmp_float_asc);
        double hi = smp[(size_t)(c * 0.9)];
        if (hi <= 0) continue;
        for (size_t q = 0; q < np; q++) F[q] += (float)(lum[q] / hi);
        ok++;
    }
    free(frame); free(lum); free(smp);
    if (!ok) { free(F); free(B); free(t); return NULL; }
    float fmax = 0;
    for (size_t q = 0; q < np; q++) { F[q] /= ok; if (F[q] > fmax) fmax = F[q]; }
    memcpy(B, F, sizeof(float) * np);
    gauss_big(B, w, h, 6, t);
    for (size_t q = 0; q < np; q++) {
        double d = B[q] > 0.25 * fmax ? F[q] / B[q] : 1;
        F[q] = (float)(d < 0.6 ? 0.6 : d > 1.2 ? 1.2 : d);
    }
    free(B); free(t);
    return F;
}

int pg_surface_analyze(PgVideo *v, const PgParams *p, PgFrameInfo *fi, PgSurface *s, PgProgress cb, void *cbd,
                       char *msg, size_t msglen)
{
    memset(s, 0, sizeof *s);
    int n = pg_video_frames(v), w = pg_video_width(v), h = pg_video_height(v), nch = pg_video_channels(v);
    int ap = p->ap_size > 16 ? p->ap_size : 200;
    if (ap > (w < h ? w : h) / 2) ap = (w < h ? w : h) / 2;
    ap &= ~3;
    s->w = w; s->h = h; s->ap = ap; s->nframes = n;
    s->step = ap / 2;
    s->ntx = w / s->step + 1;
    s->nty = h / s->step + 1;
    s->nt = s->ntx * s->nty;
    s->cstep = ap;
    s->ncx = w / ap > 0 ? w / ap : 1;
    s->ncy = h / ap > 0 ? h / ap : 1;
    s->nc = s->ncx * s->ncy;
    s->q = calloc((size_t)n * s->nt, sizeof(float));
    s->flat = calloc(s->nt, 1);
    s->cflat = calloc(s->nc, 1);
    size_t np = (size_t)w * h;
    int w2 = w / 2, h2 = h / 2, w4 = w2 / 2, h4 = h2 / 2, w8 = w4 / 2, h8 = h4 / 2;
    size_t n4 = (size_t)w4 * h4, n8 = (size_t)w8 * h8;
    float *frame = malloc(sizeof(float) * np * nch), *lum = malloc(sizeof(float) * np);
    float *d2 = malloc(sizeof(float) * (size_t)w2 * h2), *d4 = malloc(sizeof(float) * n4);
    float *f4 = malloc(sizeof(float) * n4), *r4 = malloc(sizeof(float) * n4), *p4 = malloc(sizeof(float) * n4);
    float *f8 = malloc(sizeof(float) * n8), *r8 = malloc(sizeof(float) * n8), *p8 = malloc(sizeof(float) * n8), *tmp = malloc(sizeof(float) * n4);
    if (!s->q || !s->flat || !s->cflat || !frame || !lum || !d2 || !d4 || !f4 || !r4 || !p4 || !f8 || !r8 || !p8 || !tmp) {
        snprintf(msg, msglen, _("sin memoria"));
        free(frame); free(lum); free(d2); free(d4); free(f4); free(r4); free(p4); free(f8); free(r8); free(p8); free(tmp);
        pg_surface_free(s);
        return -1;
    }
    int first = p->first > 0 ? p->first : 0, last = p->last >= 0 && p->last < n ? p->last : n - 1;
    /* El polvo del sensor, para alinear: si no, el polvo (que no se mueve) atrae la correlación a cero. */
    if (p->dust) s->dust = dust_map(v, first, last, cb, cbd, msg, msglen);
    /* Corrimiento global: contra el cuadro anterior (reducido ×8 y suavizado: sigue al Sol aunque se mueva
     * cientos de píxeles sin seguimiento), corregido contra el primero para que no se acumule el error, y
     * afinado reducido ×4. */
    double gx = 0, gy = 0, px8 = 0, py8 = 0;
    int ret = 0, have_ref = 0;
    double mb = p->ap_min_bright > 0 ? p->ap_min_bright : 0.5;
    for (int i = 0; i < n; i++) {
        PgFrameInfo *f = &fi[i];
        unsigned char user = f->flags & PG_F_USER;
        memset(f, 0, sizeof *f);
        f->flags = user;
        if (i < first || i > last) { f->flags |= PG_F_EMPTY; continue; }
        if (cb && cb(i - first, last - first + 1, _("Midiendo los cuadros…"), cbd)) { ret = -1; snprintf(msg, msglen, _("cancelado")); break; }
        if (frame_luminance(v, i, s->dust, frame, lum, msg, msglen)) { ret = -1; break; }
        down2(lum, w, h, d2);
        down2(d2, w2, h2, d4);
        memcpy(f4, d4, sizeof(float) * n4);
        blur2(f4, w4, h4, tmp);
        down2(d4, w4, h4, f8);
        blur2(f8, w8, h8, tmp);
        /* Brillo mediano de este cuadro (muestra) */
        size_t ns = n4 / 7 + 1, k = 0;
        for (size_t q = 0; q < n4 && k < ns; q += 7) tmp[k++] = d4[q];
        qsort(tmp, k, sizeof(float), cmp_float_asc);
        double med = tmp[k / 2], hi = tmp[(size_t)(k * 0.95)];
        if (!have_ref) {
            memcpy(r4, f4, sizeof(float) * n4);
            memcpy(r8, f8, sizeof(float) * n8);
            s->median = (float)med;
            have_ref = 1;
        } else {
            double dx, dy, pk;
            /* contra el anterior, en cualquier dirección hasta media imagen */
            if (!phase_rect(p8, f8, w8, h8, 0, 0, 0, &dx, &dy, &pk)) { px8 += dx; py8 += dy; }
            /* contra el primero, cerca de donde dice la cadena */
            if (!phase_rect(r8, f8, w8, h8, px8, py8, 3, &dx, &dy, &pk) && pk > 8) { px8 = dx; py8 = dy; }
            gx = 8 * px8;
            gy = 8 * py8;
            /* afinado ×4 contra el primero, a menos de 3 px reducidos */
            if (!phase_rect(r4, f4, w4, h4, gx / 4, gy / 4, 3, &dx, &dy, &pk) && pk > 8) { gx = 4 * dx; gy = 4 * dy; f->peak = (float)pk; }
            else f->flags |= PG_F_BADALIGN;
        }
        memcpy(p8, f8, sizeof(float) * n8);
        f->dx = (float)gx;
        f->dy = (float)gy;
        f->cx = (float)(w / 2.0 + gx);
        f->cy = (float)(h / 2.0 + gy);
        /* Celdas: nitidez de cada una; el brillo y la nota del cuadro, solo con las que caen sobre el disco
         * en este cuadro (el Sol puede entrar y salir del campo). */
        double qs = 0, bs = 0;
        int nq = 0;
        float *qt = s->q + (size_t)i * s->nt;
        double thr = mb * (hi > 0 ? hi : med);
        /* (en la grilla fija del cuadro: el lienzo se elige al final; pg_surface_stack las traduce) */
        for (int t = 0; t < s->nt; t++) {
            int x, y;
            pg_surface_cell(s, t, &x, &y);
            double mean, q = cell_q(d2, w2, h2, x / 2.0, y / 2.0, ap / 4, &mean);
            qt[t] = (float)q;
            if (mean > thr && x >= ap / 2 && y >= ap / 2 && x <= w - ap / 2 && y <= h - ap / 2) { qs += q; bs += mean; nq++; }
        }
        f->q = (float)(nq ? qs / nq : 0);
        f->bright = (float)(nq ? bs / nq : 0);
        f->diam = (float)(w > h ? w : h);
        if (nq == 0) f->flags |= PG_F_EMPTY;
    }
    if (cb) cb(1, 1, "", cbd);
    free(frame); free(lum); free(d2); free(d4); free(f4); free(r4); free(p4); free(f8); free(r8); free(p8); free(tmp);
    if (ret) { pg_surface_free(s); return -1; }
    /* El lienzo: la mediana de los corrimientos. */
    {
        float *cx = malloc(sizeof(float) * n), *cy = malloc(sizeof(float) * n);
        int m = 0;
        if (cx && cy) {
            for (int i = 0; i < n; i++) if (!(fi[i].flags & PG_F_EMPTY)) { cx[m] = fi[i].dx; cy[m] = fi[i].dy; m++; }
            if (m) {
                qsort(cx, m, sizeof(float), cmp_float_asc);
                qsort(cy, m, sizeof(float), cmp_float_asc);
                s->ox = cx[m / 2];
                s->oy = cy[m / 2];
            }
        }
        free(cx); free(cy);
    }
    float qmax = 0;
    for (int i = 0; i < n; i++) if (!(fi[i].flags & (PG_F_EMPTY | PG_F_USER)) && fi[i].q > qmax) qmax = fi[i].q;
    for (int i = 0; i < n; i++) fi[i].qn = qmax > 0 ? fi[i].q / qmax : 0;
    return s->nt;
}

static int cmp_float_desc(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? 1 : x > y ? -1 : 0;
}

/* La nitidez de la celda t del lienzo en el cuadro i: la de la celda fija del cuadro que cae ahí (0 si el
 * lugar quedó fuera del cuadro). */
static float cell_at(const PgSurface *s, const PgFrameInfo *fi, int i, int t)
{
    int x, y;
    pg_surface_cell(s, t, &x, &y);
    double fx = x + fi[i].dx - s->ox, fy = y + fi[i].dy - s->oy;
    if (fx < s->ap / 2.0 || fy < s->ap / 2.0 || fx > s->w - s->ap / 2.0 || fy > s->h - s->ap / 2.0) return 0;
    /* interpolada entre las cuatro celdas fijas vecinas */
    double gx = fx / s->step, gy = fy / s->step;
    int cx = (int)floor(gx), cy = (int)floor(gy);
    if (cx < 0) cx = 0;
    if (cy < 0) cy = 0;
    if (cx > s->ntx - 2) cx = s->ntx - 2;
    if (cy > s->nty - 2) cy = s->nty - 2;
    double ax = gx - cx, ay = gy - cy;
    const float *q = s->q + (size_t)i * s->nt;
    return (float)((1 - ay) * ((1 - ax) * q[cy * s->ntx + cx] + ax * q[cy * s->ntx + cx + 1])
                   + ay * ((1 - ax) * q[(cy + 1) * s->ntx + cx] + ax * q[(cy + 1) * s->ntx + cx + 1]));
}

int pg_surface_stack(PgVideo *v, const PgParams *p, PgFrameInfo *fi, PgSurface *s, PmImage **out,
                     PmImage **noise, PgProgress cb, void *cbd, char *msg, size_t msglen)
{
    *out = NULL;
    if (noise) *noise = NULL;
    int n = pg_video_frames(v), w = s->w, h = s->h, vch = pg_video_channels(v);
    int nch = p->mono ? 1 : vch, ap = s->ap;
    size_t np = (size_t)w * h;
    /* Cuadros elegidos: globales (para la referencia y las celdas sin detalle) y por celda. */
    int ngood = pg_select(p, fi, n);
    if (ngood < 1) { snprintf(msg, msglen, _("no hay cuadros para apilar")); return -1; }
    double keep = p->by_count ? (double)p->keep_n / n * 100 : p->keep_pct;
    if (keep <= 0 || keep > 100) keep = 50;
    unsigned char *sel = calloc((size_t)n * s->nt, 1);
    float *col = malloc(sizeof(float) * n);
    if (!sel || !col) { free(sel); free(col); snprintf(msg, msglen, _("sin memoria")); return -1; }
    int navail = 0;
    for (int i = 0; i < n; i++) if (!(fi[i].flags & (PG_F_EMPTY | PG_F_USER))) navail++;
    int kt = (int)ceil(navail * keep / 100.0);
    if (kt < 1) kt = 1;
    /* El mapa de polvo se usa también al apilar solo si el Sol recorrió buena parte del cuadro (sin
     * seguimiento, recentrado). Si se movió poco, el promedio de los cuadros todavía tiene las manchas y la
     * granulación, y dividir por él les sacaría contraste. */
    if (s->dust) {
        float *xs = malloc(sizeof(float) * n), *ys = malloc(sizeof(float) * n);
        int m = 0, f0 = n, f1 = -1;
        if (xs && ys)
            for (int i = 0; i < n; i++)
                if (!(fi[i].flags & (PG_F_EMPTY | PG_F_USER))) {
                    xs[m] = fi[i].dx; ys[m] = fi[i].dy; m++;
                    if (i < f0) f0 = i;
                    if (i > f1) f1 = i;
                }
        if (m > 10) {
            qsort(xs, m, sizeof(float), cmp_float_asc);
            qsort(ys, m, sizeof(float), cmp_float_asc);
            double sx2 = xs[m * 9 / 10] - xs[m / 10], sy2 = ys[m * 9 / 10] - ys[m / 10];
            if (hypot(sx2, sy2) < 0.3 * (w < h ? w : h)) { free(s->dust); s->dust = NULL; }
        }
        free(xs); free(ys);
    }
    /* Brillo de referencia: la mediana del brillo de los cuadros buenos. Cada cuadro se lleva a ese brillo
     * antes de sumarlo (una nube fina o bruma cambia el brillo de un cuadro a otro, y cada celda usa
     * cuadros distintos: sin esto quedarían parches de brillo). */
    double bref = 0;
    {
        int m = 0;
        for (int i = 0; i < n; i++) if (!(fi[i].flags & (PG_F_EMPTY | PG_F_USER)) && fi[i].bright > 0) col[m++] = fi[i].bright;
        if (m) { qsort(col, m, sizeof(float), cmp_float_asc); bref = col[m / 2]; }
    }
    /* La referencia: el promedio de los mejores cuadros globales, cada uno corrido por su desplazamiento global. */
    int rn = p->ref_n > 1 ? p->ref_n : 20;
    int *order = malloc(sizeof(int) * n);
    float *frame = malloc(sizeof(float) * np * vch), *lum = malloc(sizeof(float) * np), *ref = calloc(np, sizeof(float));
    float *rcount = calloc(np, sizeof(float));
    int ok = order && frame && lum && ref && rcount;
    int ret = 0;
    if (ok) {
        int m = 0;
        for (int i = 0; i < n; i++) if (!(fi[i].flags & (PG_F_EMPTY | PG_F_USER))) order[m++] = i;
        /* por calidad global, de mayor a menor */
        for (int a = 1; a < m; a++) {
            int x = order[a], b = a - 1;
            while (b >= 0 && fi[order[b]].q < fi[x].q) { order[b + 1] = order[b]; b--; }
            order[b + 1] = x;
        }
        if (rn > m) rn = m;
        for (int k = 0; k < rn && !ret; k++) {
            int i = order[k];
            if (cb && cb(k, rn, _("Armando la referencia…"), cbd)) { ret = -1; snprintf(msg, msglen, _("cancelado")); break; }
            if (frame_luminance(v, i, s->dust, frame, lum, msg, msglen)) { ret = -1; break; }
            double gk = bref > 0 && fi[i].bright > 0 ? bref / fi[i].bright : 1;
            double Gx = fi[i].dx - s->ox, Gy = fi[i].dy - s->oy;
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) {
                    float val = (float)(gk * bilin(lum, w, h, x + Gx, y + Gy));
                    if (val == val) { ref[(size_t)y * w + x] += val; rcount[(size_t)y * w + x] += 1; }
                }
        }
        for (size_t k = 0; k < np; k++) ref[k] = rcount[k] > 0 ? ref[k] / rcount[k] : NAN;
    }
    free(rcount);
    free(order);
    /* Acumuladores. */
    double *acc = ok && !ret ? calloc(np * nch, sizeof(double)) : NULL;
    float *wacc = acc ? calloc(np, sizeof(float)) : NULL;
    float *half = noise && wacc ? calloc(4 * np, sizeof(float)) : NULL;
    int w2 = w / 2, h2 = h / 2, w4 = w2 / 2, h4 = h2 / 2;
    float *d2 = malloc(sizeof(float) * (size_t)w2 * h2), *d4 = malloc(sizeof(float) * (size_t)w4 * h4);
    float *r4 = malloc(sizeof(float) * (size_t)w4 * h4);
    int nw = pow2_ge(ap / 4);
    if (nw < 32) nw = 32;
    float *wa = malloc(sizeof(float) * (size_t)nw * nw), *wb = malloc(sizeof(float) * (size_t)nw * nw);
    float *patch = malloc(sizeof(float) * (size_t)ap * ap * vch), *pl = malloc(sizeof(float) * (size_t)ap * ap);
    double *hann = malloc(sizeof(double) * ap);
    double *sx = malloc(sizeof(double) * s->nc), *sy = malloc(sizeof(double) * s->nc);
    if (!ret && (!acc || !wacc || (noise && !half) || !d2 || !d4 || !r4 || !wa || !wb || !patch || !pl || !hann || !sx || !sy)) {
        snprintf(msg, msglen, _("sin memoria"));
        ret = -1;
    }
    if (!ret) {
        /* Referencia reducida para la correlación (NaN → la mediana). */
        float *rf = malloc(sizeof(float) * np);
        if (rf) {
            for (size_t k = 0; k < np; k++) rf[k] = ref[k] == ref[k] ? ref[k] : s->median;
            down2(rf, w, h, d2);
            down2(d2, w2, h2, r4);
            memcpy(ref, rf, sizeof(float) * np);
            free(rf);
        }
        for (int k = 0; k < ap; k++) {
            double c = cos(M_PI * (k + 0.5 - ap / 2.0) / ap);
            hann[k] = c * c;
        }
        /* Celdas y puntos sin detalle, ahora sobre la referencia: más oscuros que ap_min_bright × el disco
         * (cielo fuera del limbo). Usan el corrimiento global y los mejores cuadros globales. */
        double mb = p->ap_min_bright > 0 ? p->ap_min_bright : 0.5, disk = 0;
        {
            size_t m4 = (size_t)w4 * h4, k = 0;
            float *tmp = malloc(sizeof(float) * (m4 / 5 + 1));
            if (tmp) {
                for (size_t q = 0; q < m4; q += 5) tmp[k++] = r4[q];
                qsort(tmp, k, sizeof(float), cmp_float_asc);
                disk = tmp[(size_t)(k * 0.95)];
                free(tmp);
            }
        }
        for (int t = 0; t < s->nt; t++) {
            int x, y;
            pg_surface_cell(s, t, &x, &y);
            double mean;
            cell_q(r4, w4, h4, x / 4.0, y / 4.0, ap / 8, &mean);
            s->flat[t] = mean < mb * disk;
        }
        for (int c = 0; c < s->nc; c++) {
            int x, y;
            pg_surface_ap(s, c, &x, &y);
            double mean;
            cell_q(r4, w4, h4, x / 4.0, y / 4.0, ap / 8, &mean);
            s->cflat[c] = mean < mb * disk;
        }
    for (int t = 0; t < s->nt; t++) {
        if (s->flat[t]) {
            for (int i = 0; i < n; i++) sel[(size_t)i * s->nt + t] = (fi[i].flags & PG_F_USED) != 0;
            continue;
        }
        int m = 0;
        for (int i = 0; i < n; i++) if (!(fi[i].flags & (PG_F_EMPTY | PG_F_USER))) col[m++] = cell_at(s, fi, i, t);
        if (!m) continue;
        qsort(col, m, sizeof(float), cmp_float_desc);
        float thr = col[(kt < m ? kt : m) - 1];
        for (int i = 0; i < n; i++)
            if (!(fi[i].flags & (PG_F_EMPTY | PG_F_USER)) && cell_at(s, fi, i, t) > 0 && cell_at(s, fi, i, t) >= thr)
                sel[(size_t)i * s->nt + t] = 1;
    }
    }
    int used = 0, cnt = 0;
    for (int i = 0; i < n && !ret; i++) {
        int any = 0;
        for (int t = 0; t < s->nt; t++) if (sel[(size_t)i * s->nt + t]) { any = 1; break; }
        fi[i].flags &= ~PG_F_USED;
        if (!any) continue;
        if (cb && cb(i, n, _("Alineando por puntos y apilando…"), cbd)) { ret = -1; snprintf(msg, msglen, _("cancelado")); break; }
        if (frame_luminance(v, i, s->dust, frame, lum, msg, msglen)) { ret = -1; break; }
        down2(lum, w, h, d2);
        down2(d2, w2, h2, d4);
        double Gx = fi[i].dx - s->ox, Gy = fi[i].dy - s->oy;
        /* Corrimiento de cada punto de alineado: el global, corregido por la correlación reducida y LK. */
        double pks = 0;
        int npk = 0;
        for (int c = 0; c < s->nc; c++) {
            sx[c] = Gx;
            sy[c] = Gy;
            if (s->cflat[c]) continue;
            int x, y;
            pg_surface_ap(s, c, &x, &y);
            int rx = (int)floor(x / 4.0 - nw / 2.0 + 0.5), ry = (int)floor(y / 4.0 - nw / 2.0 + 0.5);
            int fx = rx + (int)floor(Gx / 4 + 0.5), fy = ry + (int)floor(Gy / 4 + 0.5);
            /* Una ventana que se sale de la imagen correlaciona el borde, no el detalle: ahí, el global. */
            if (rx < 0 || ry < 0 || fx < 0 || fy < 0 || rx + nw > w4 || ry + nw > h4 || fx + nw > w4 || fy + nw > h4) continue;
            window(r4, w4, h4, rx, ry, nw, wa);
            window(d4, w4, h4, fx, fy, nw, wb);
            double dx, dy, pk;
            if (pg_phase_shift(wa, wb, nw, &dx, &dy, &pk)) continue;
            double tx = 4.0 * (fx - rx + dx), ty = 4.0 * (fy - ry + dy);
            if (pk < 5 || fabs(tx - Gx) > ap / 4.0 || fabs(ty - Gy) > ap / 4.0) continue;
            double lx = tx, ly = ty;
            int lkn = ap / 2 < 128 ? ap / 2 : 128;
            if (!lk_refine(ref, lum, w, h, x, y, lkn, &lx, &ly) && fabs(lx - tx) < 3 && fabs(ly - ty) < 3) { tx = lx; ty = ly; }
            sx[c] = tx;
            sy[c] = ty;
            pks += pk;
            npk++;
        }
        fi[i].peak = (float)(npk ? pks / npk : fi[i].peak);
        /* Mono: el cuadro se reduce a la luminancia. */
        const float *src = p->mono ? lum : frame;
        double wq = p->weight ? fmax(fi[i].qn, 0.05) : 1.0;
        double gk = bref > 0 && fi[i].bright > 0 ? bref / fi[i].bright : 1;
        float *hs = half ? half + (size_t)(cnt & 1) * 2 * np : NULL;
        cnt++;
        for (int t = 0; t < s->nt; t++) {
            if (!sel[(size_t)i * s->nt + t]) continue;
            int x, y;
            pg_surface_cell(s, t, &x, &y);
            /* El corrimiento en el centro de la celda: interpolado entre los puntos de alineado. */
            double gxp = (x - s->cstep / 2.0) / s->cstep, gyp = (y - s->cstep / 2.0) / s->cstep;
            if (gxp < 0) gxp = 0;
            if (gyp < 0) gyp = 0;
            if (gxp > s->ncx - 1) gxp = s->ncx - 1;
            if (gyp > s->ncy - 1) gyp = s->ncy - 1;
            int ix = (int)floor(gxp), iy = (int)floor(gyp);
            if (ix >= s->ncx - 1) ix = s->ncx > 1 ? s->ncx - 2 : 0;
            if (iy >= s->ncy - 1) iy = s->ncy > 1 ? s->ncy - 2 : 0;
            double ax = s->ncx > 1 ? gxp - ix : 0, ay = s->ncy > 1 ? gyp - iy : 0;
            int c00 = iy * s->ncx + ix, c10 = c00 + (s->ncx > 1), c01 = c00 + (s->ncy > 1) * s->ncx, c11 = c01 + (s->ncx > 1);
            double ddx = (1 - ay) * ((1 - ax) * sx[c00] + ax * sx[c10]) + ay * ((1 - ax) * sx[c01] + ax * sx[c11]);
            double ddy = (1 - ay) * ((1 - ax) * sy[c00] + ax * sy[c10]) + ay * ((1 - ax) * sy[c01] + ax * sy[c11]);
            /* La ventana ap × ap centrada en (x, y) de la referencia está en (x + d, y + d) del cuadro. */
            int nc = p->mono ? 1 : vch;
            if (p->interp == PG_INTERP_BILINEAR) pg_crop(src, w, h, nc, x + ddx, y + ddy, ap, patch);
            else pg_crop_lanczos(src, w, h, nc, x + ddx, y + ddy, ap, patch);
            if (hs) {
                if (nc == 1) memcpy(pl, patch, sizeof(float) * (size_t)ap * ap);
                else pg_luminance(patch, ap, ap, nc, pl);
            }
            int x0 = x - ap / 2, y0 = y - ap / 2;
            for (int j = 0; j < ap; j++) {
                int Y = y0 + j;
                if (Y < 0 || Y >= h) continue;
                for (int k = 0; k < ap; k++) {
                    int X = x0 + k;
                    if (X < 0 || X >= w) continue;
                    size_t q = (size_t)j * ap + k, o = (size_t)Y * w + X;
                    int good = 1;
                    for (int ch = 0; ch < nch; ch++) if (patch[(size_t)ch * ap * ap + q] != patch[(size_t)ch * ap * ap + q]) good = 0;
                    if (!good) continue;
                    double wt = wq * hann[j] * hann[k];
                    for (int ch = 0; ch < nch; ch++) acc[(size_t)ch * np + o] += wt * gk * patch[(size_t)ch * ap * ap + q];
                    wacc[o] += (float)wt;
                    if (hs) { hs[o] += (float)(wt * gk * pl[q]); hs[np + o] += (float)wt; }
                }
            }
        }
        fi[i].flags |= PG_F_USED;
        used++;
    }
    if (cb) cb(1, 1, "", cbd);
    if (!ret) {
        /* Se recorta al rectángulo donde todo recibió peso de sobra (sin bordes a medias). */
        float wmax = 0;
        for (size_t k = 0; k < np; k++) if (wacc[k] > wmax) wmax = wacc[k];
        int X0 = w, X1 = -1, Y0 = h, Y1 = -1;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                if (wacc[(size_t)y * w + x] > 0.3f * wmax) {
                    if (x < X0) X0 = x;
                    if (x > X1) X1 = x;
                    if (y < Y0) Y0 = y;
                    if (y > Y1) Y1 = y;
                }
        if (X1 < X0) { snprintf(msg, msglen, _("no hay cuadros para apilar")); ret = -1; }
        else {
            int W = X1 - X0 + 1, H = Y1 - Y0 + 1;
            PmImage *img = pm_image_new(W, H, nch);
            PmImage *nz = noise ? pm_image_new(W, H, 1) : NULL;
            if (!img) { snprintf(msg, msglen, _("sin memoria")); ret = -1; }
            else {
                for (int ch = 0; ch < nch; ch++)
                    for (int y = 0; y < H; y++)
                        for (int x = 0; x < W; x++) {
                            size_t o = (size_t)(y + Y0) * w + x + X0;
                            pm_plane(img, ch)[(size_t)y * W + x] = wacc[o] > 0.02f * wmax ? (float)(acc[(size_t)ch * np + o] / wacc[o]) : NAN;
                        }
                if (nz)
                    for (int y = 0; y < H; y++)
                        for (int x = 0; x < W; x++) {
                            size_t o = (size_t)(y + Y0) * w + x + X0;
                            nz->data[(size_t)y * W + x] = half[np + o] > 0 && half[3 * np + o] > 0
                                ? 0.5f * (half[o] / half[np + o] - half[2 * np + o] / half[3 * np + o]) : 0;
                        }
                *out = img;
                if (noise) *noise = nz;
            }
        }
    }
    free(sel); free(col); free(frame); free(lum); free(ref); free(acc); free(wacc); free(half);
    free(d2); free(d4); free(r4); free(wa); free(wb); free(patch); free(pl); free(hann); free(sx); free(sy);
    if (!ret && used == 0) { snprintf(msg, msglen, _("no hay cuadros para apilar")); return -1; }
    return ret;
}
