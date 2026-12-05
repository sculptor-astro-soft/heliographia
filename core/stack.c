/* Planetographia — calidad de cada cuadro, alineado y apilado.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "stack.h"
#include "fft.h"
#include "gettext.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void pg_params_default(PgParams *p)
{
    memset(p, 0, sizeof *p);
    p->roi = 0;
    p->track = 1;
    p->thresh = 0.25;
    p->quality = PG_Q_LAPLACE;
    p->blur = 1.0;
    p->align = PG_ALIGN_PHASE;
    p->ref = PG_REF_BEST_N;
    p->ref_n = 10;
    p->ref_frame = 0;
    p->keep_pct = 25;
    p->keep_n = 500;
    p->weight = 1;
    p->first = 0;
    p->last = -1;
    p->interp = PG_INTERP_LANCZOS;
    p->drizzle = 1;
    p->drop = 0.7;
    p->mode = PG_MODE_DISC;
    p->ap_size = 200;
    p->ap_min_bright = 0.5;
    p->mono = 0;
}

void pg_params_for_target(const char *target, PgParams *p)
{
    if (target && !strcmp(target, "Sol")) {
        p->mode = PG_MODE_SURFACE;
        p->ap_size = 200;
        p->ap_min_bright = 0.5;
        p->mono = 1;
        p->dust = 1;
        p->by_count = 0;
        p->keep_pct = 50;
        p->ref_n = 20;
    } else if (target && !strcmp(target, "Luna")) {
        p->mode = PG_MODE_SURFACE;
        p->ap_size = 150;
        p->ap_min_bright = 0.25;
        p->mono = 1;
        p->by_count = 0;
        p->keep_pct = 25;
        p->ref_n = 20;
    } else {
        p->mode = PG_MODE_DISC;
        p->mono = 0;
        p->dust = 0;
        p->by_count = 0;
        p->keep_pct = 25;
    }
}

const char *pg_quality_name(PgQuality q)
{
    static const char *N[] = { N_("laplaciano"), N_("gradiente"), N_("Brenner") };
    return (unsigned)q < PG_Q_COUNT ? _(N[q]) : "?";
}

const char *pg_align_name(PgAlign a)
{
    static const char *N[] = { N_("centroide"), N_("centroide + correlación de fase") };
    return (unsigned)a < PG_ALIGN_COUNT ? _(N[a]) : "?";
}

const char *pg_ref_name(PgRef r)
{
    static const char *N[] = { N_("el mejor cuadro"), N_("promedio de los mejores"), N_("un cuadro elegido") };
    return (unsigned)r < PG_REF_COUNT ? _(N[r]) : "?";
}

/* ------------------------------------------------------------------ medidas */

void pg_luminance(const float *frame, int w, int h, int nch, float *lum)
{
    size_t np = (size_t)w * h;
    if (nch < 3) { memcpy(lum, frame, sizeof(float) * np); return; }
    for (size_t k = 0; k < np; k++)
        lum[k] = 0.299f * frame[k] + 0.587f * frame[np + k] + 0.114f * frame[2 * np + k];
}

static int cmp_float(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y;
}

int pg_find_planet(const float *lum, int w, int h, double thresh, double *cx, double *cy, double *diam,
                   double *bright, int *edge)
{
    /* Fondo y ruido: mediana y desviación absoluta mediana del borde del cuadro (robustas aunque el
     * planeta toque un borde). */
    int step = (w + h) > 4000 ? 4 : 1;
    size_t cap = (size_t)(2 * (w + h) / step + 8), nb = 0;
    float *bs = malloc(sizeof(float) * cap);
    if (!bs) return -1;
    for (int x = 0; x < w && nb + 2 <= cap; x += step) { bs[nb++] = lum[x]; bs[nb++] = lum[(size_t)(h - 1) * w + x]; }
    for (int y = 0; y < h && nb + 2 <= cap; y += step) { bs[nb++] = lum[(size_t)y * w]; bs[nb++] = lum[(size_t)y * w + w - 1]; }
    qsort(bs, nb, sizeof(float), cmp_float);
    double bg = bs[nb / 2];
    for (size_t k = 0; k < nb; k++) bs[k] = fabsf(bs[k] - (float)bg);
    qsort(bs, nb, sizeof(float), cmp_float);
    double noise = 1.4826 * bs[nb / 2];
    free(bs);
    /* Máximo robusto: el máximo de promedios 3×3 en una grilla (un píxel caliente no lo mueve). */
    double mx = -1e30;
    for (int y = 1; y < h - 1; y += 2)
        for (int x = 1; x < w - 1; x += 2) {
            const float *r0 = lum + (size_t)(y - 1) * w + x, *r1 = r0 + w, *r2 = r1 + w;
            double s = r0[-1] + r0[0] + r0[1] + r1[-1] + r1[0] + r1[1] + r2[-1] + r2[0] + r2[1];
            if (s > mx) mx = s;
        }
    mx /= 9;
    if (!(mx > bg + 5 * noise + 1e-6)) return -1;
    double t = bg + thresh * (mx - bg);
    double sw = 0, sx = 0, sy = 0, sv = 0;
    size_t cnt = 0;
    int x0 = w, x1 = -1, y0 = h, y1 = -1;
    for (int y = 0; y < h; y++) {
        const float *row = lum + (size_t)y * w;
        for (int x = 0; x < w; x++) {
            double v = row[x];
            if (v <= t) continue;
            double wt = v - t;
            sw += wt; sx += wt * x; sy += wt * y;
            sv += v; cnt++;
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
        }
    }
    if (cnt < 4 || sw <= 0) return -1;
    *cx = sx / sw;
    *cy = sy / sw;
    /* Tamaño: lo más ancho de lo que pasa el umbral (Saturno con los anillos es mucho más ancho que alto). */
    *diam = fmax(x1 - x0 + 1, y1 - y0 + 1);
    if (bright) *bright = sv / cnt - bg;
    if (edge) *edge = x0 <= 0 || y0 <= 0 || x1 >= w - 1 || y1 >= h - 1;
    return 0;
}

/* Suavizado gaussiano separable de una ventana n×n en el lugar (tmp: n·n). */
static void gauss_blur(float *a, int n, double sigma, float *tmp)
{
    if (sigma <= 0.05) return;
    int R = (int)ceil(3 * sigma);
    if (R > 8) R = 8;
    double k[17], s = 0;
    for (int i = -R; i <= R; i++) { k[i + R] = exp(-0.5 * i * i / (sigma * sigma)); s += k[i + R]; }
    for (int i = 0; i <= 2 * R; i++) k[i] /= s;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            double acc = 0;
            for (int i = -R; i <= R; i++) {
                int xx = x + i < 0 ? 0 : x + i >= n ? n - 1 : x + i;
                acc += k[i + R] * a[(size_t)y * n + xx];
            }
            tmp[(size_t)y * n + x] = (float)acc;
        }
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            double acc = 0;
            for (int i = -R; i <= R; i++) {
                int yy = y + i < 0 ? 0 : y + i >= n ? n - 1 : y + i;
                acc += k[i + R] * tmp[(size_t)yy * n + x];
            }
            a[(size_t)y * n + x] = (float)acc;
        }
}

double pg_sharpness(const float *win, int n, PgQuality q, double blur)
{
    size_t np = (size_t)n * n;
    float *a = malloc(sizeof(float) * np), *tmp = malloc(sizeof(float) * np);
    if (!a || !tmp) { free(a); free(tmp); return 0; }
    double mean = 0;
    size_t nv = 0;
    for (size_t k = 0; k < np; k++) {
        float v = win[k];
        if (v != v) v = 0;   /* fuera del cuadro */
        a[k] = v;
        mean += v; nv++;
    }
    mean /= nv ? nv : 1;
    gauss_blur(a, n, blur, tmp);
    double s = 0;
    size_t m = 0;
    for (int y = 2; y < n - 2; y++)
        for (int x = 2; x < n - 2; x++) {
            const float *c = a + (size_t)y * n + x;
            double v;
            if (q == PG_Q_GRADIENT) {
                double gx = (c[1 - n] + 2 * c[1] + c[1 + n]) - (c[-1 - n] + 2 * c[-1] + c[-1 + n]);
                double gy = (c[n - 1] + 2 * c[n] + c[n + 1]) - (c[-n - 1] + 2 * c[-n] + c[-n + 1]);
                v = gx * gx + gy * gy;
            } else if (q == PG_Q_BRENNER) {
                double d = c[2] - c[0], e = c[2 * n] - c[0];
                v = d * d + e * e;
            } else {
                double L = 4 * c[0] - c[-1] - c[1] - c[-n] - c[n];
                v = L * L;
            }
            s += v;
            m++;
        }
    free(a);
    free(tmp);
    if (!m || mean <= 0) return 0;
    /* Dividido por el brillo al cuadrado: una nube fina que baja el brillo no cambia la nota. */
    return s / m / (mean * mean) * 1e4;
}

/* ------------------------------------------------------------------ recorte y correlación */

void pg_crop(const float *frame, int w, int h, int nch, double cx, double cy, int roi, float *out)
{
    size_t np = (size_t)w * h, no = (size_t)roi * roi;
    double ox = cx - roi / 2.0, oy = cy - roi / 2.0;   /* el píxel (i, j) de la ventana es (ox+i, oy+j) */
    for (int j = 0; j < roi; j++) {
        double sy = oy + j;
        int y0 = (int)floor(sy);
        double fy = sy - y0;
        for (int i = 0; i < roi; i++) {
            double sx = ox + i;
            int x0 = (int)floor(sx);
            double fx = sx - x0;
            size_t o = (size_t)j * roi + i;
            if (x0 < 0 || y0 < 0 || x0 + 1 >= w || y0 + 1 >= h) {
                int xi = (int)floor(sx + 0.5), yi = (int)floor(sy + 0.5);
                for (int c = 0; c < nch; c++)
                    out[c * no + o] = (xi >= 0 && yi >= 0 && xi < w && yi < h) ? frame[c * np + (size_t)yi * w + xi] : NAN;
                continue;
            }
            size_t k = (size_t)y0 * w + x0;
            double w00 = (1 - fx) * (1 - fy), w10 = fx * (1 - fy), w01 = (1 - fx) * fy, w11 = fx * fy;
            for (int c = 0; c < nch; c++) {
                const float *p = frame + c * np + k;
                out[c * no + o] = (float)(w00 * p[0] + w10 * p[1] + w01 * p[w] + w11 * p[w + 1]);
            }
        }
    }
}

static double sinc(double x) { return fabs(x) < 1e-9 ? 1 : sin(M_PI * x) / (M_PI * x); }
static double lanczos3(double x) { return fabs(x) >= 3 ? 0 : sinc(x) * sinc(x / 3); }

/* Los 6 pesos de Lanczos-3 para una fracción f (el punto está f después del vecino 0), normalizados. */
static void lanczos_w(double f, double *wt)
{
    double s = 0;
    for (int k = 0; k < 6; k++) { wt[k] = lanczos3(f - (k - 2)); s += wt[k]; }
    for (int k = 0; k < 6; k++) wt[k] /= s;
}

void pg_crop_lanczos(const float *frame, int w, int h, int nch, double cx, double cy, int roi, float *out)
{
    size_t np = (size_t)w * h, no = (size_t)roi * roi;
    double ox = cx - roi / 2.0, oy = cy - roi / 2.0;
    int x0 = (int)floor(ox), y0 = (int)floor(oy);
    double wx[6], wy[6];
    lanczos_w(ox - x0, wx);
    lanczos_w(oy - y0, wy);
    /* El corrimiento es el mismo para toda la ventana: primero las filas, después las columnas. */
    int rows = roi + 5;
    float *tmp = malloc(sizeof(float) * (size_t)rows * roi);
    if (!tmp) { pg_crop(frame, w, h, nch, cx, cy, roi, out); return; }
    for (int c = 0; c < nch; c++) {
        const float *f = frame + c * np;
        for (int r = 0; r < rows; r++) {
            int y = y0 - 2 + r;
            for (int i = 0; i < roi; i++) {
                double acc = 0;
                int ok = y >= 0 && y < h;
                for (int k = 0; k < 6 && ok; k++) {
                    int x = x0 + i - 2 + k;
                    if (x < 0 || x >= w) { ok = 0; break; }
                    acc += wx[k] * f[(size_t)y * w + x];
                }
                tmp[(size_t)r * roi + i] = ok ? (float)acc : NAN;
            }
        }
        for (int j = 0; j < roi; j++)
            for (int i = 0; i < roi; i++) {
                double acc = 0;
                for (int k = 0; k < 6; k++) acc += wy[k] * tmp[(size_t)(j + k) * roi + i];
                out[c * no + (size_t)j * roi + i] = (float)acc;
            }
    }
    free(tmp);
}

double pg_stack_bits(const PmImage *stack, const PmImage *noise, int n, double *frame_bits)
{
    if (frame_bits) *frame_bits = -1;
    if (!stack || !noise || noise->w != stack->w || noise->h != stack->h) return -1;
    size_t np = (size_t)stack->w * stack->h;
    float *L = malloc(sizeof(float) * np);
    if (!L) return -1;
    pg_luminance(stack->data, stack->w, stack->h, stack->nchan, L);
    double mx = 0;
    for (size_t i = 0; i < np; i++) if (L[i] == L[i] && L[i] > mx) mx = L[i];
    double s = 0, ss = 0;
    size_t k = 0;
    for (size_t i = 0; i < np; i++)
        if (L[i] == L[i] && L[i] > 0.25 * mx && noise->data[i] == noise->data[i]) { s += noise->data[i]; ss += (double)noise->data[i] * noise->data[i]; k++; }
    free(L);
    if (k < 20 || mx <= 0) return -1;
    double sd = sqrt(fmax(ss / k - (s / k) * (s / k), 0));
    if (sd <= 0) return -1;
    if (frame_bits && n > 0) *frame_bits = log2(mx / (sd * sqrt((double)n)));
    return log2(mx / sd);
}

PmImage *pg_resample(const PmImage *in, double factor)
{
    if (factor <= 0) return NULL;
    int W = (int)floor(in->w * factor + 0.5), H = (int)floor(in->h * factor + 0.5);
    if (W < 1 || H < 1) return NULL;
    PmImage *out = pm_image_new(W, H, in->nchan);
    float *tmp = malloc(sizeof(float) * (size_t)W * in->h);
    if (!out || !tmp) { pm_image_free(out); free(tmp); return NULL; }
    /* Al reducir, el núcleo se estira (si no, aparece aliasing). */
    double sc = factor < 1 ? factor : 1;
    int R = (int)ceil(3 / sc);
    for (int c = 0; c < in->nchan; c++) {
        const float *f = pm_plane((PmImage *)in, c);
        float *o = pm_plane(out, c);
        for (int X = 0; X < W; X++) {
            double x = (X + 0.5) / factor - 0.5;
            int xc = (int)floor(x);
            double wt[64], s = 0;
            int n = 0;
            for (int k = xc - R + 1; k <= xc + R && n < 64; k++, n++) { wt[n] = lanczos3((x - k) * sc); s += wt[n]; }
            for (int y = 0; y < in->h; y++) {
                double acc = 0;
                n = 0;
                for (int k = xc - R + 1; k <= xc + R && n < 64; k++, n++) {
                    int kk = k < 0 ? 0 : k >= in->w ? in->w - 1 : k;
                    float v = f[(size_t)y * in->w + kk];
                    acc += wt[n] * (v == v ? v : 0);
                }
                tmp[(size_t)y * W + X] = (float)(acc / s);
            }
        }
        for (int Y = 0; Y < H; Y++) {
            double y = (Y + 0.5) / factor - 0.5;
            int yc = (int)floor(y);
            double wt[64], s = 0;
            int n = 0;
            for (int k = yc - R + 1; k <= yc + R && n < 64; k++, n++) { wt[n] = lanczos3((y - k) * sc); s += wt[n]; }
            for (int X = 0; X < W; X++) {
                double acc = 0;
                n = 0;
                for (int k = yc - R + 1; k <= yc + R && n < 64; k++, n++) {
                    int kk = k < 0 ? 0 : k >= in->h ? in->h - 1 : k;
                    acc += wt[n] * tmp[(size_t)kk * W + X];
                }
                o[(size_t)Y * W + X] = (float)(acc / s);
            }
        }
    }
    free(tmp);
    return out;
}

/* Drizzle: cada píxel del cuadro cae como una gota cuadrada (lado drop, en píxeles de entrada) sobre la
 * grilla de salida, s veces más fina, en su lugar exacto según el alineado; cada píxel de salida recibe
 * la parte de la gota que le cae encima. ox, oy: dónde empieza la ventana en el cuadro. */
static void drizzle_add(const float *fr, const float *flum, int w, int h, int nch, double ox, double oy, int roi,
                        double s, double drop, double wt, double *acc, double *wacc, double *hs)
{
    int R = (int)floor(roi * s + 0.5);
    size_t np = (size_t)w * h, no = (size_t)R * R;
    double half = drop * s / 2;
    int xa = (int)floor(ox) - 1, xb = (int)ceil(ox + roi) + 1, ya = (int)floor(oy) - 1, yb = (int)ceil(oy + roi) + 1;
    if (xa < 0) xa = 0;
    if (ya < 0) ya = 0;
    if (xb > w) xb = w;
    if (yb > h) yb = h;
    for (int y = ya; y < yb; y++)
        for (int x = xa; x < xb; x++) {
            size_t k = (size_t)y * w + x;
            int ok = 1;
            for (int c = 0; c < nch; c++) if (fr[c * np + k] != fr[c * np + k]) ok = 0;
            if (!ok) continue;
            /* El centro del píxel (x, y) es la posición (x − ox + 0,5) en bordes de la ventana. */
            double ux = (x - ox + 0.5) * s, uy = (y - oy + 0.5) * s;
            double x0 = ux - half, x1 = ux + half, y0 = uy - half, y1 = uy + half;
            int I0 = (int)floor(x0), I1 = (int)ceil(x1), J0 = (int)floor(y0), J1 = (int)ceil(y1);
            for (int J = J0; J < J1; J++) {
                if (J < 0 || J >= R) continue;
                double oyv = fmin(y1, J + 1) - fmax(y0, J);
                if (oyv <= 0) continue;
                for (int I = I0; I < I1; I++) {
                    if (I < 0 || I >= R) continue;
                    double oxv = fmin(x1, I + 1) - fmax(x0, I);
                    if (oxv <= 0) continue;
                    double a = wt * oxv * oyv;
                    size_t q = (size_t)J * R + I;
                    for (int c = 0; c < nch; c++) acc[c * no + q] += a * fr[c * np + k];
                    wacc[q] += a;
                    if (hs) { hs[q] += a * flum[k]; hs[no + q] += a; }
                }
            }
        }
}

static int pow2_at_least(int v) { int p = 16; while (p < v) p <<= 1; return p; }

/* Ventana n×n → buffer complejo N×N (centrado), menos su media y con ventana de Hann. */
static void to_complex(const float *src, int n, int N, float *dst)
{
    memset(dst, 0, sizeof(float) * 2 * (size_t)N * N);
    double mean = 0;
    size_t cnt = 0;
    for (size_t k = 0; k < (size_t)n * n; k++)
        if (src[k] == src[k]) { mean += src[k]; cnt++; }
    mean /= cnt ? cnt : 1;
    int off = (N - n) / 2;
    for (int y = 0; y < n; y++) {
        double hy = 0.5 - 0.5 * cos(2 * M_PI * (y + 0.5) / n);
        for (int x = 0; x < n; x++) {
            double hx = 0.5 - 0.5 * cos(2 * M_PI * (x + 0.5) / n);
            float v = src[(size_t)y * n + x];
            if (v != v) v = (float)mean;
            dst[2 * ((size_t)(y + off) * N + x + off)] = (float)((v - mean) * hx * hy);
        }
    }
}

int pg_phase_shift(const float *ref, const float *img, int n, double *dx, double *dy, double *peak)
{
    int N = pow2_at_least(n);
    size_t NN = (size_t)N * N;
    float *A = malloc(sizeof(float) * 2 * NN), *B = malloc(sizeof(float) * 2 * NN);
    if (!A || !B) { free(A); free(B); return -1; }
    to_complex(ref, n, N, A);
    to_complex(img, n, N, B);
    if (pm_fft2d(A, N, N, 0) || pm_fft2d(B, N, N, 0)) { free(A); free(B); return -1; }
    /* Espectro cruzado normalizado: B·conj(A)/|B·conj(A)|; su inversa tiene un pico en d. */
    for (size_t k = 0; k < NN; k++) {
        double ar = A[2 * k], ai = A[2 * k + 1], br = B[2 * k], bi = B[2 * k + 1];
        double re = br * ar + bi * ai, im = bi * ar - br * ai;
        double m = sqrt(re * re + im * im);
        /* Un poco de peso a las frecuencias con señal (correlación de fase «suave»). */
        double s = m > 1e-12 ? 1.0 / pow(m, 0.85) : 0;
        A[2 * k] = (float)(re * s);
        A[2 * k + 1] = (float)(im * s);
    }
    free(B);
    if (pm_fft2d(A, N, N, 1)) { free(A); return -1; }
    size_t best = 0;
    double bv = -1e30;
    for (size_t k = 0; k < NN; k++)
        if (A[2 * k] > bv) { bv = A[2 * k]; best = k; }
    int px = (int)(best % N), py = (int)(best / N);
    #define AT(x, y) A[2 * ((size_t)((((y) % N) + N) % N) * N + (size_t)((((x) % N) + N) % N))]
    double c = AT(px, py), l = AT(px - 1, py), r = AT(px + 1, py), u = AT(px, py - 1), d = AT(px, py + 1);
    #undef AT
    double fx = 0, fy = 0, den;
    den = l - 2 * c + r;
    if (fabs(den) > 1e-20) fx = 0.5 * (l - r) / den;
    den = u - 2 * c + d;
    if (fabs(den) > 1e-20) fy = 0.5 * (u - d) / den;
    fx = fx > 0.5 ? 0.5 : fx < -0.5 ? -0.5 : fx;
    fy = fy > 0.5 ? 0.5 : fy < -0.5 ? -0.5 : fy;
    double sx = px + fx, sy = py + fy;
    if (sx > N / 2) sx -= N;
    if (sy > N / 2) sy -= N;
    *dx = sx;
    *dy = sy;
    /* Confianza: relación pico/lóbulo (PSR), el pico contra la media y la dispersión del resto
     * de la superficie de correlación, fuera de un cuadrado de 11×11 alrededor del pico. */
    if (peak) {
        double s1 = 0, s2 = 0;
        size_t m = 0;
        for (int y = 0; y < N; y++) {
            int dy0 = abs(y - py);
            if (dy0 > N / 2) dy0 = N - dy0;
            for (int x = 0; x < N; x++) {
                int dx0 = abs(x - px);
                if (dx0 > N / 2) dx0 = N - dx0;
                if (dx0 <= 5 && dy0 <= 5) continue;
                double v = A[2 * ((size_t)y * N + x)];
                s1 += v; s2 += v * v; m++;
            }
        }
        double mean = m ? s1 / m : 0, sd = m ? sqrt(fmax(s2 / m - mean * mean, 1e-30)) : 1;
        *peak = (c - mean) / sd;
    }
    free(A);
    return 0;
}

/* ------------------------------------------------------------------ primera pasada */

static int clamp_roi(int roi, int w, int h)
{
    int m = w < h ? w : h;
    if (roi > m) roi = m;
    roi &= ~1;
    if (roi < 16) roi = 16;
    return roi;
}

int pg_analyze(PgVideo *v, const PgParams *p, PgFrameInfo *fi, PgProgress cb, void *cbd, char *msg, size_t msglen)
{
    int n = pg_video_frames(v), w = pg_video_width(v), h = pg_video_height(v), nch = pg_video_channels(v);
    int first = p->first < 0 ? 0 : p->first, last = p->last < 0 || p->last >= n ? n - 1 : p->last;
    float *fr = malloc(sizeof(float) * (size_t)w * h * nch), *lum = malloc(sizeof(float) * (size_t)w * h);
    if (!fr || !lum) { free(fr); free(lum); snprintf(msg, msglen, _("sin memoria")); return -1; }
    for (int i = 0; i < n; i++) {
        unsigned char keep = fi[i].flags & PG_F_USER;
        memset(&fi[i], 0, sizeof fi[i]);
        fi[i].flags = keep;
    }
    /* La ventana: la pedida, o 1.6 veces el diámetro del planeta en un cuadro del medio. */
    int roi = p->roi;
    if (roi <= 0) {
        double cx, cy, d = 0, b;
        int e;
        for (int k = 0; k < 5 && d <= 0; k++) {
            int i = first + (last - first) * (k + 1) / 6;
            if (pg_video_read(v, i, fr, msg, msglen)) continue;
            pg_luminance(fr, w, h, nch, lum);
            if (pg_find_planet(lum, w, h, p->thresh, &cx, &cy, &d, &b, &e)) d = 0;
        }
        roi = d > 0 ? (int)ceil(d * 1.6 + 16) : 256;
    }
    roi = clamp_roi(roi, w, h);
    float *win = malloc(sizeof(float) * (size_t)roi * roi);
    if (!win) { free(fr); free(lum); snprintf(msg, msglen, _("sin memoria")); return -1; }
    int ret = roi;
    for (int i = first; i <= last; i++) {
        if (cb && i % 8 == 0 && cb(i - first, last - first + 1, _("Midiendo la calidad"), cbd)) { ret = -1; snprintf(msg, msglen, _("cancelado")); break; }
        if (pg_video_read(v, i, fr, msg, msglen)) { fi[i].flags |= PG_F_EMPTY; continue; }
        pg_luminance(fr, w, h, nch, lum);
        double cx, cy, d, b;
        int edge = 0;
        if (pg_find_planet(lum, w, h, p->thresh, &cx, &cy, &d, &b, &edge)) {
            fi[i].flags |= PG_F_EMPTY;
            continue;
        }
        if (!p->track) { cx = p->roi_x; cy = p->roi_y; }
        fi[i].cx = (float)cx;
        fi[i].cy = (float)cy;
        fi[i].diam = (float)d;
        fi[i].bright = (float)b;
        if (edge) fi[i].flags |= PG_F_EDGE;
        pg_crop(lum, w, h, 1, cx, cy, roi, win);
        fi[i].q = (float)pg_sharpness(win, roi, p->quality, p->blur);
    }
    for (int i = 0; i < first; i++) fi[i].flags |= PG_F_EMPTY;
    for (int i = last + 1; i < n; i++) fi[i].flags |= PG_F_EMPTY;
    if (cb) cb(1, 1, _("Midiendo la calidad"), cbd);
    free(fr);
    free(lum);
    free(win);
    return ret;
}

/* ------------------------------------------------------------------ selección */

static int cmp_desc(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? 1 : x > y ? -1 : 0;
}

int pg_select(const PgParams *p, PgFrameInfo *fi, int n)
{
    if (n <= 0) return 0;
    float qmax = 0;
    int cand = 0;
    for (int i = 0; i < n; i++) {
        fi[i].flags &= (unsigned char)~PG_F_USED;
        if (!(fi[i].flags & (PG_F_EMPTY)) && fi[i].q > qmax) qmax = fi[i].q;
    }
    for (int i = 0; i < n; i++) fi[i].qn = qmax > 0 && !(fi[i].flags & PG_F_EMPTY) ? fi[i].q / qmax : 0;
    float *q = malloc(sizeof(float) * (size_t)n);
    if (!q) return 0;
    for (int i = 0; i < n; i++)
        if (!(fi[i].flags & (PG_F_EMPTY | PG_F_EDGE | PG_F_USER)) && fi[i].qn >= p->min_q) q[cand++] = fi[i].qn;
    if (!cand) { free(q); return 0; }
    qsort(q, (size_t)cand, sizeof(float), cmp_desc);
    int keep = p->by_count ? p->keep_n : (int)ceil(cand * p->keep_pct / 100.0);
    if (keep < 1) keep = 1;
    if (keep > cand) keep = cand;
    float cut = q[keep - 1];
    free(q);
    int used = 0;
    for (int i = 0; i < n && used < keep; i++)
        if (!(fi[i].flags & (PG_F_EMPTY | PG_F_EDGE | PG_F_USER)) && fi[i].qn >= p->min_q && fi[i].qn > cut) {
            fi[i].flags |= PG_F_USED;
            used++;
        }
    /* Los empatados con el corte, hasta completar. */
    for (int i = 0; i < n && used < keep; i++)
        if (!(fi[i].flags & (PG_F_EMPTY | PG_F_EDGE | PG_F_USER | PG_F_USED)) && fi[i].qn >= p->min_q && fi[i].qn == cut) {
            fi[i].flags |= PG_F_USED;
            used++;
        }
    return used;
}

int pg_reference(const PgParams *p, const PgFrameInfo *fi, int n)
{
    if (p->ref == PG_REF_FRAME && p->ref_frame >= 0 && p->ref_frame < n && !(fi[p->ref_frame].flags & PG_F_EMPTY))
        return p->ref_frame;
    int best = -1;
    for (int i = 0; i < n; i++)
        if ((fi[i].flags & PG_F_USED) && (best < 0 || fi[i].q > fi[best].q)) best = i;
    return best;
}

/* ------------------------------------------------------------------ segunda pasada */

typedef struct { int i; float q; } IdxQ;
static int cmp_idxq(const void *a, const void *b)
{
    const IdxQ *x = a, *y = b;
    return x->q < y->q ? 1 : x->q > y->q ? -1 : 0;
}

int pg_stack(PgVideo *v, const PgParams *p, int roi, PgFrameInfo *fi, PmImage **out, PgProgress cb, void *cbd,
             char *msg, size_t msglen)
{
    return pg_stack_noise(v, p, roi, fi, out, NULL, cb, cbd, msg, msglen);
}

int pg_stack_noise(PgVideo *v, const PgParams *p, int roi, PgFrameInfo *fi, PmImage **out, PmImage **noise,
                   PgProgress cb, void *cbd, char *msg, size_t msglen)
{
    *out = NULL;
    if (noise) *noise = NULL;
    int n = pg_video_frames(v), w = pg_video_width(v), h = pg_video_height(v), nch = pg_video_channels(v);
    roi = clamp_roi(roi, w, h);
    size_t no = (size_t)roi * roi;
    double dz = p->drizzle > 1.01 ? p->drizzle : 1;
    int R = dz > 1 ? (int)floor(roi * dz + 0.5) : roi;
    size_t nout = (size_t)R * R;
    int nused = 0;
    for (int i = 0; i < n; i++)
        if (fi[i].flags & PG_F_USED) nused++;
    if (!nused) { snprintf(msg, msglen, _("no hay cuadros elegidos para apilar")); return -1; }
    float *fr = malloc(sizeof(float) * (size_t)w * h * nch), *win = malloc(sizeof(float) * no * nch);
    float *lum = malloc(sizeof(float) * no), *ref = calloc(no, sizeof(float));
    double *acc = calloc(nout * nch, sizeof(double)), *wacc = calloc(nout, sizeof(double));
    /* Dos medios apilados (cuadros alternados), en luminancia: su diferencia es el ruido del apilado. */
    double *half = noise ? calloc(4 * nout, sizeof(double)) : NULL;
    float *flum = dz > 1 && noise ? malloc(sizeof(float) * (size_t)w * h) : NULL;
    if (!fr || !win || !lum || !ref || !acc || !wacc || (noise && !half) || (dz > 1 && noise && !flum)) {
        free(half); free(flum);
        free(fr); free(win); free(lum); free(ref); free(acc); free(wacc);
        snprintf(msg, msglen, _("sin memoria"));
        return -1;
    }
    int ret = 0, total = nused;
    /* Referencia. */
    int refi = pg_reference(p, fi, n);
    int nref = p->ref == PG_REF_BEST_N ? (p->ref_n < 1 ? 1 : p->ref_n) : 1;
    IdxQ *order = malloc(sizeof(IdxQ) * (size_t)n);
    int no_ = 0;
    if (order) {
        for (int i = 0; i < n; i++)
            if (fi[i].flags & PG_F_USED) { order[no_].i = i; order[no_].q = fi[i].q; no_++; }
        qsort(order, (size_t)no_, sizeof(IdxQ), cmp_idxq);
    }
    if (p->ref != PG_REF_BEST_N || !order) nref = 1;
    if (nref > no_) nref = no_ ? no_ : 1;
    double *racc = calloc(no, sizeof(double));
    int *rcnt = calloc(no, sizeof(int));
    for (int k = 0; k < nref && racc && rcnt; k++) {
        int i = p->ref == PG_REF_BEST_N && order ? order[k].i : refi;
        if (i < 0) break;
        if (pg_video_read(v, i, fr, msg, msglen)) continue;
        pg_crop(fr, w, h, nch, fi[i].cx, fi[i].cy, roi, win);
        pg_luminance(win, roi, roi, nch, lum);
        for (size_t q = 0; q < no; q++)
            if (lum[q] == lum[q]) { racc[q] += lum[q]; rcnt[q]++; }
    }
    for (size_t q = 0; q < no; q++) ref[q] = rcnt && rcnt[q] ? (float)(racc[q] / rcnt[q]) : NAN;
    free(racc);
    free(rcnt);
    free(order);
    /* Apilado. */
    int k = 0;
    double qsum = 0;
    for (int i = 0; i < n; i++) {
        if (!(fi[i].flags & PG_F_USED)) continue;
        if (cb && k % 4 == 0 && cb(k, total, _("Alineando y apilando"), cbd)) { ret = -1; snprintf(msg, msglen, _("cancelado")); break; }
        k++;
        if (pg_video_read(v, i, fr, msg, msglen)) continue;
        double cx = fi[i].cx, cy = fi[i].cy;
        fi[i].dx = fi[i].dy = 0;
        fi[i].peak = 0;
        if (p->align == PG_ALIGN_PHASE) {
            pg_crop(fr, w, h, nch, cx, cy, roi, win);
            pg_luminance(win, roi, roi, nch, lum);
            double dx, dy, pk;
            if (!pg_phase_shift(ref, lum, roi, &dx, &dy, &pk)) {
                fi[i].peak = (float)pk;
                if (fabs(dx) < roi / 4.0 && fabs(dy) < roi / 4.0) {
                    fi[i].dx = (float)dx;
                    fi[i].dy = (float)dy;
                    cx += dx;
                    cy += dy;
                } else fi[i].flags |= PG_F_BADALIGN;
                if (pk < 6) fi[i].flags |= PG_F_BADALIGN;
            }
        }
        double wt = p->weight ? fmax(fi[i].qn, 0.05) : 1.0;
        qsum += wt;
        if (dz > 1) {
            if (flum) pg_luminance(fr, w, h, nch, flum);
            drizzle_add(fr, flum, w, h, nch, cx - roi / 2.0, cy - roi / 2.0, roi, dz, p->drop > 0 ? p->drop : 0.7, wt, acc,
                        wacc, half ? half + (size_t)(k & 1) * 2 * nout : NULL);
            continue;
        }
        if (p->interp == PG_INTERP_LANCZOS) pg_crop_lanczos(fr, w, h, nch, cx, cy, roi, win);
        else pg_crop(fr, w, h, nch, cx, cy, roi, win);
        if (half) pg_luminance(win, roi, roi, nch, lum);
        double *hs = half ? half + (size_t)(k & 1) * 2 * no : NULL;
        for (size_t q = 0; q < no; q++) {
            int ok = 1;
            for (int c = 0; c < nch; c++)
                if (win[c * no + q] != win[c * no + q]) ok = 0;
            if (!ok) continue;
            for (int c = 0; c < nch; c++) acc[c * no + q] += wt * win[c * no + q];
            wacc[q] += wt;
            if (hs) { hs[q] += wt * lum[q]; hs[no + q] += wt; }
        }
    }
    if (cb && ret == 0) cb(total, total, _("Alineando y apilando"), cbd);
    if (ret == 0) {
        PmImage *img = pm_image_new(R, R, nch);
        if (!img) { snprintf(msg, msglen, _("sin memoria")); ret = -1; }
        else {
            /* Con drizzle, lo que recibió muy poco (menos de un 2 % del peso típico) queda vacío. */
            double wmin = 0;
            if (dz > 1) { double sw = 0; for (size_t q = 0; q < nout; q++) sw += wacc[q]; wmin = 0.02 * sw / nout; }
            for (int c = 0; c < nch; c++)
                for (size_t q = 0; q < nout; q++)
                    pm_plane(img, c)[q] = wacc[q] > wmin && wacc[q] > 0 ? (float)(acc[c * nout + q] / wacc[q]) : NAN;
            *out = img;
        }
        if (half && img) {
            PmImage *nz = pm_image_new(R, R, 1);
            if (nz) {
                for (size_t q = 0; q < nout; q++)
                    nz->data[q] = half[nout + q] > 0 && half[3 * nout + q] > 0
                                ? (float)(0.5 * (half[q] / half[nout + q] - half[2 * nout + q] / half[3 * nout + q])) : 0;
                *noise = nz;
            }
        }
    }
    (void)qsum;
    free(half); free(flum);
    free(fr); free(win); free(lum); free(ref); free(acc); free(wacc);
    return ret;
}

/* ------------------------------------------------------------------ escala */

double pg_plate_scale(double pixel_um, double focal_mm)
{
    if (focal_mm <= 0) return 0;
    return 206.264806 * pixel_um / focal_mm;
}

int pg_disc_measure(const PmImage *img, double *cx, double *cy, double *major, double *minor, double *angle)
{
    int w = img->w, h = img->h;
    float *lum = malloc(sizeof(float) * (size_t)w * h);
    if (!lum) return -1;
    pg_luminance(img->data, w, h, img->nchan, lum);
    double mn = 1e30, mx = -1e30;
    for (size_t k = 0; k < (size_t)w * h; k++) {
        if (lum[k] != lum[k]) continue;
        if (lum[k] < mn) mn = lum[k];
        if (lum[k] > mx) mx = lum[k];
    }
    /* Mitad entre el fondo (el borde) y el brillo típico del disco. */
    double x0, y0, d, b;
    int e;
    for (size_t k = 0; k < (size_t)w * h; k++)
        if (lum[k] != lum[k]) lum[k] = (float)mn;
    if (pg_find_planet(lum, w, h, 0.25, &x0, &y0, &d, &b, &e)) { free(lum); return -1; }
    double t = mn + 0.5 * b;
    double s = 0, sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (lum[(size_t)y * w + x] > t) { s++; sx += x; sy += y; sxx += (double)x * x; syy += (double)y * y; sxy += (double)x * y; }
    free(lum);
    if (s < 10) return -1;
    double mxx = sxx / s - (sx / s) * (sx / s), myy = syy / s - (sy / s) * (sy / s), mxy = sxy / s - (sx / s) * (sy / s);
    double tr = mxx + myy, det = mxx * myy - mxy * mxy, disc = sqrt(fmax(tr * tr / 4 - det, 0));
    double l1 = tr / 2 + disc, l2 = tr / 2 - disc;
    *cx = sx / s;
    *cy = sy / s;
    /* Elipse llena: el segundo momento sobre el eje es (semieje)²/4. */
    *major = 4 * sqrt(fmax(l1, 0));
    *minor = 4 * sqrt(fmax(l2, 0));
    *angle = 0.5 * atan2(2 * mxy, mxx - myy) * 180 / M_PI;
    (void)mx;
    return 0;
}
