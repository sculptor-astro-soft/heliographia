/* Heliographia — búsqueda del limbo solar.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "limb.h"
#include "gettext.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------- luminancia y niveles ---------- */

static float *luminance(const PmImage *img, int *own)
{
    size_t n = (size_t)img->w * (size_t)img->h;
    if (img->nchan < 3) { *own = 0; return img->data; }
    float *l = malloc(n * sizeof *l);
    if (!l) return NULL;
    const float *r = pm_plane(img, 0), *g = pm_plane(img, 1), *b = pm_plane(img, 2);
    for (size_t i = 0; i < n; i++) l[i] = (r[i] + g[i] + b[i]) / 3.0f;
    *own = 1;
    return l;
}

static int cmpf(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    return (x > y) - (x < y);
}

/* Percentiles 1 y 99 de una muestra de hasta ~250 mil píxeles. */
static void levels(const float *l, int w, int h, double *p1, double *p99)
{
    size_t n = (size_t)w * (size_t)h, step = n / 250000 + 1, m = 0;
    float *s = malloc((n / step + 1) * sizeof *s);
    if (!s) { *p1 = 0; *p99 = 1; return; }
    for (size_t i = 0; i < n; i += step) if (l[i] == l[i]) s[m++] = l[i];
    if (!m) { free(s); *p1 = 0; *p99 = 1; return; }
    qsort(s, m, sizeof *s, cmpf);
    *p1 = s[(size_t)(0.01 * (m - 1))];
    *p99 = s[(size_t)(0.99 * (m - 1))];
    free(s);
}

/* ---------- puntos del limbo ---------- */

typedef struct {
    HgLimbPoint *p;
    int n, cap;
} PtList;

static void push(PtList *L, double x, double y, double nx, double ny)
{
    if (L->n == L->cap) {
        int nc = L->cap ? L->cap * 2 : 256;
        HgLimbPoint *q = realloc(L->p, (size_t)nc * sizeof *q);
        if (!q) return;
        L->p = q;
        L->cap = nc;
    }
    L->p[L->n++] = (HgLimbPoint){ x, y, nx, ny, 0 };
}

/* Una línea de largo len (valores v[0..len-1], v[0] en el borde). Si el cielo toca el borde (los
 * primeros píxeles están por debajo de t_sky) y más adentro hay disco, devuelve la posición sub-píxel
 * del limbo (distancia desde el borde) y los niveles locales de cielo y de disco.
 *
 * El limbo es el PUNTO DE INFLEXIÓN del perfil (el máximo de la derivada), no el cruce a mitad de
 * camino entre el cielo y el disco: con luz difusa (cielo en ~25/255, una aureola que cae al alejarse
 * del limbo) y el oscurecimiento al limbo fuerte de la luz blanca, el disco junto al borde queda a
 * apenas 2–3 veces el cielo, y la mitad del escalón se corre hacia adentro. El máximo de la derivada
 * no depende de esos niveles. min_step: el escalón cielo → disco mínimo para aceptar la línea. */
static int scan_line(const float *v, int len, double t_sky, double min_step, double *pos, double *lsky, double *ldisk)
{
    if (len < 40) return 0;
    if (!(v[0] < t_sky) || !(v[1] < t_sky) || !(v[2] < t_sky)) return 0;
    int x = 3;
    while (x < len - 1 && !(v[x] >= t_sky && v[x + 1] >= t_sky)) x++;
    if (x >= len - 26) return 0;
    double ds = 0, dd = 0;
    int ns = 0, nd = 0;
    for (int i = x - 24; i <= x - 6; i++) if (i >= 0 && v[i] == v[i]) { ds += v[i]; ns++; }
    for (int i = x + 6; i <= x + 24; i++) if (i < len && v[i] == v[i]) { dd += v[i]; nd++; }
    if (nd < 5) return 0;
    if (ns < 1) {            /* el cruce está pegado al borde: el cielo son los primeros píxeles */
        for (int i = 0; i < x; i++) if (v[i] == v[i]) { ds += v[i]; ns++; }
        if (ns < 1) return 0;
    }
    ds /= ns;
    dd /= nd;
    if (!(dd - ds > min_step)) return 0;
    /* máximo de la derivada del perfil suavizado (1-2-1), cerca del cruce */
    int lo = x - 16 > 2 ? x - 16 : 2, hi = x + 16 < len - 3 ? x + 16 : len - 3, best = -1;
    double gbest = 0, g[40];
    for (int i = lo; i <= hi; i++) {
        double sp = 0.25 * v[i + 2] + 0.5 * v[i + 1] + 0.25 * v[i];
        double sm = 0.25 * v[i] + 0.5 * v[i - 1] + 0.25 * v[i - 2];
        g[i - lo] = sp - sm;
        if (g[i - lo] > gbest) { gbest = g[i - lo]; best = i; }
    }
    if (best < 0) return 0;
    double off = 0;
    if (best > lo && best < hi) {
        double gm = g[best - 1 - lo], g0 = g[best - lo], gp = g[best + 1 - lo], den = gm - 2 * g0 + gp;
        if (den < 0) off = 0.5 * (gm - gp) / den;
        if (off > 0.5) off = 0.5;
        if (off < -0.5) off = -0.5;
    }
    *pos = best + off;
    *lsky = ds;
    *ldisk = dd;
    return 1;
}

/* Nivel del cielo: un percentil bajo de los píxeles del borde del cuadro (si el cielo toca el borde,
 * es lo más oscuro que hay en él). */
static double border_sky(const float *l, int w, int h)
{
    size_t n = 2 * (size_t)w + 2 * (size_t)h, m = 0;
    float *b = malloc(n * sizeof *b);
    if (!b) return 0;
    for (int x = 0; x < w; x++) { b[m++] = l[x]; b[m++] = l[(size_t)(h - 1) * w + x]; }
    for (int y = 0; y < h; y++) { b[m++] = l[(size_t)y * w]; b[m++] = l[(size_t)y * w + w - 1]; }
    size_t k = 0;
    for (size_t i = 0; i < m; i++) if (b[i] == b[i]) b[k++] = b[i];
    double v = 0;
    if (k) { qsort(b, k, sizeof *b, cmpf); v = b[k / 20]; }
    free(b);
    return v;
}

int hg_limb_points(const PmImage *img, HgLimbPoint **pts, double *sky, double *disk)
{
    *pts = NULL;
    int own = 0, w = img->w, h = img->h;
    float *l = luminance(img, &own);
    if (!l) return 0;
    double p1, p99;
    levels(l, w, h, &p1, &p99);
    PtList L = { 0 };
    if (!(p99 - p1 > 0.25 * fabs(p99))) {      /* sin contraste: no hay cielo en el cuadro */
        if (own) free(l);
        if (sky) *sky = p1;
        if (disk) *disk = p99;
        return 0;
    }
    /* Umbral grueso cielo/disco cerca del cielo: con el oscurecimiento al limbo de la luz blanca el
     * borde del disco puede quedar a ~0.3 del centro, y un umbral alto lo deja afuera. */
    double sky0 = border_sky(l, w, h);
    if (sky0 > p1 + 0.5 * (p99 - p1)) sky0 = p1;
    double t = sky0 + 0.15 * (p99 - sky0), min_step = 0.12 * (p99 - sky0);
    int len = w > h ? w : h;
    float *buf = malloc((size_t)len * sizeof *buf);
    double ssum = 0, dsum = 0;
    int nlev = 0;
    if (!buf) { if (own) free(l); return 0; }
    int step = (w < h ? w : h) / 400 + 1;

    for (int pass = 0; pass < 4; pass++) {
        int lines = pass < 2 ? h : w;
        int n = pass < 2 ? w : h;
        for (int k = 0; k < lines; k += step) {
            for (int i = 0; i < n; i++) {
                int x, y;
                switch (pass) {
                case 0: x = i;         y = k;         break;   /* desde la izquierda */
                case 1: x = w - 1 - i; y = k;         break;   /* desde la derecha */
                case 2: x = k;         y = i;         break;   /* desde abajo (fila 0) */
                default: x = k;        y = h - 1 - i; break;   /* desde arriba */
                }
                buf[i] = l[(size_t)y * w + x];
            }
            double pos, ls, ld;
            if (!scan_line(buf, n, t, min_step, &pos, &ls, &ld)) continue;
            ssum += ls; dsum += ld; nlev++;
            switch (pass) {
            case 0: push(&L, pos, k, 1, 0); break;
            case 1: push(&L, w - 1 - pos, k, -1, 0); break;
            case 2: push(&L, k, pos, 0, 1); break;
            default: push(&L, k, h - 1 - pos, 0, -1); break;
            }
        }
    }
    free(buf);
    if (own) free(l);
    if (sky) *sky = nlev ? ssum / nlev : p1;
    if (disk) *disk = nlev ? dsum / nlev : p99;
    *pts = L.p;
    return L.n;
}

/* ---------- ajuste ---------- */

static unsigned long long rng = 88172645463325252ULL;
static unsigned rnd(unsigned n)
{
    rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
    return (unsigned)(rng % n);
}

static double tol_for(double r)
{
    return fmin(5.0, fmax(2.0, 0.002 * r));
}

static int count_inliers(HgLimbPoint *p, int n, double cx, double cy, double r, double tol, int mark)
{
    int c = 0;
    for (int i = 0; i < n; i++) {
        double dx = cx - p[i].x, dy = cy - p[i].y;
        double d = hypot(dx, dy);
        int in = fabs(d - r) < tol && dx * p[i].nx + dy * p[i].ny > 0;
        if (mark) p[i].inlier = in;
        c += in;
    }
    return c;
}

/* Gauss-Newton sobre los puntos marcados. free_r: 3 parámetros. */
static void refine(HgLimbPoint *p, int n, double *cx, double *cy, double *r, int free_r)
{
    for (int it = 0; it < 20; it++) {
        double A[3][3] = { { 0 } }, b[3] = { 0 };
        for (int i = 0; i < n; i++) {
            if (!p[i].inlier) continue;
            double dx = p[i].x - *cx, dy = p[i].y - *cy, d = hypot(dx, dy);
            if (d < 1e-9) continue;
            double J[3] = { -dx / d, -dy / d, -1 }, res = d - *r;
            for (int a = 0; a < 3; a++) {
                b[a] -= J[a] * res;
                for (int c = 0; c < 3; c++) A[a][c] += J[a] * J[c];
            }
        }
        double dcx, dcy, dr = 0;
        if (free_r) {
            double det = A[0][0] * (A[1][1] * A[2][2] - A[1][2] * A[2][1])
                       - A[0][1] * (A[1][0] * A[2][2] - A[1][2] * A[2][0])
                       + A[0][2] * (A[1][0] * A[2][1] - A[1][1] * A[2][0]);
            if (fabs(det) < 1e-12) return;
            /* Cramer */
            double M[3][3];
            double sol[3];
            for (int k = 0; k < 3; k++) {
                memcpy(M, A, sizeof M);
                for (int a = 0; a < 3; a++) M[a][k] = b[a];
                sol[k] = (M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1])
                        - M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0])
                        + M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0])) / det;
            }
            dcx = sol[0]; dcy = sol[1]; dr = sol[2];
        } else {
            double det = A[0][0] * A[1][1] - A[0][1] * A[1][0];
            if (fabs(det) < 1e-12) return;
            dcx = (b[0] * A[1][1] - A[0][1] * b[1]) / det;
            dcy = (A[0][0] * b[1] - A[1][0] * b[0]) / det;
        }
        *cx += dcx; *cy += dcy; *r += dr;
        if (fabs(dcx) + fabs(dcy) + fabs(dr) < 1e-4) break;
    }
}

static int cmpd(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static double arc_span(const HgLimbPoint *p, int n, double cx, double cy)
{
    double *a = malloc((size_t)n * sizeof *a);
    int m = 0;
    if (!a) return 0;
    for (int i = 0; i < n; i++)
        if (p[i].inlier) a[m++] = atan2(p[i].y - cy, p[i].x - cx) * 180.0 / M_PI;
    if (m < 2) { free(a); return 0; }
    qsort(a, (size_t)m, sizeof *a, cmpd);
    double gap = a[0] + 360.0 - a[m - 1];
    for (int i = 1; i < m; i++) if (a[i] - a[i - 1] > gap) gap = a[i] - a[i - 1];
    free(a);
    return 360.0 - gap;
}

int hg_limb_fit_points(HgLimbPoint *p, int n, double r_fixed, HgLimbFit *f)
{
    int fixed = r_fixed > 0;
    memset(f, 0, sizeof *f);
    f->fixed_radius = fixed;
    f->npoints = n;
    if (n < (fixed ? 5 : 8)) {
        snprintf(f->msg, sizeof f->msg, n ? _("muy pocos puntos de limbo (%d)") : _("no se ve el limbo"), n);
        return 0;
    }
    double best_c[3] = { 0 };
    int best = 0;
    rng = 88172645463325252ULL;   /* resultados repetibles */
    for (int it = 0; it < 400; it++) {
        double cx, cy, r;
        if (fixed) {
            int i = (int)rnd((unsigned)n), j = (int)rnd((unsigned)n);
            if (i == j) continue;
            double mx = 0.5 * (p[i].x + p[j].x), my = 0.5 * (p[i].y + p[j].y);
            double dx = p[j].x - p[i].x, dy = p[j].y - p[i].y, d = hypot(dx, dy);
            if (d < 2 || d / 2 >= r_fixed) continue;
            double hh = sqrt(r_fixed * r_fixed - d * d / 4);
            double px = -dy / d, py = dx / d;
            cx = mx + hh * px; cy = my + hh * py;
            if ((cx - p[i].x) * p[i].nx + (cy - p[i].y) * p[i].ny <= 0) { cx = mx - hh * px; cy = my - hh * py; }
            r = r_fixed;
        } else {
            int i = (int)rnd((unsigned)n), j = (int)rnd((unsigned)n), k = (int)rnd((unsigned)n);
            if (i == j || j == k || i == k) continue;
            double ax = p[i].x, ay = p[i].y, bx = p[j].x, by = p[j].y, qx = p[k].x, qy = p[k].y;
            double d = 2 * (ax * (by - qy) + bx * (qy - ay) + qx * (ay - by));
            if (fabs(d) < 1e-9) continue;
            double a2 = ax * ax + ay * ay, b2 = bx * bx + by * by, c2 = qx * qx + qy * qy;
            cx = (a2 * (by - qy) + b2 * (qy - ay) + c2 * (ay - by)) / d;
            cy = (a2 * (qx - bx) + b2 * (ax - qx) + c2 * (bx - ax)) / d;
            r = hypot(ax - cx, ay - cy);
            if (r < 10 || r > 1e6) continue;
        }
        double tol = tol_for(r);
        int c = count_inliers(p, n, cx, cy, r, tol, 0);
        if (c > best) { best = c; best_c[0] = cx; best_c[1] = cy; best_c[2] = r; }
    }
    if (best < (fixed ? 5 : 8)) {
        snprintf(f->msg, sizeof f->msg, _("los puntos no forman un arco de limbo"));
        return 0;
    }
    double cx = best_c[0], cy = best_c[1], r = best_c[2];
    for (int pass = 0; pass < 3; pass++) {
        count_inliers(p, n, cx, cy, r, tol_for(r), 1);
        refine(p, n, &cx, &cy, &r, !fixed);
    }
    double tol = tol_for(r), ss = 0;
    int m = count_inliers(p, n, cx, cy, r, tol, 1);
    for (int i = 0; i < n; i++)
        if (p[i].inlier) { double e = hypot(p[i].x - cx, p[i].y - cy) - r; ss += e * e; }
    f->ok = 1;
    f->cx = cx; f->cy = cy; f->r = r;
    f->ninliers = m;
    f->rms = m ? sqrt(ss / m) : 0;
    f->span_deg = arc_span(p, n, cx, cy);
    /* Un arco de limbo verdadero tiene un largo razonable. */
    double chord = 2 * r * sin(fmin(f->span_deg, 180.0) * M_PI / 360.0);
    if (m < (fixed ? 5 : 8) || chord < fmax(60, 0.03 * r) || !(r > 0) || !isfinite(r)) {
        f->ok = 0;
        snprintf(f->msg, sizeof f->msg, _("no se ve el limbo (arco demasiado corto)"));
        return 0;
    }
    if (!fixed && f->span_deg < 60)
        snprintf(f->msg, sizeof f->msg, _("arco de %.0f°: el radio libre es poco confiable"), f->span_deg);
    return 1;
}

int hg_limb_fit(const PmImage *img, double r_fixed, HgLimbFit *f)
{
    HgLimbPoint *p;
    double sky, disk;
    int n = hg_limb_points(img, &p, &sky, &disk);
    int ok = hg_limb_fit_points(p, n, r_fixed, f);
    f->sky = sky;
    f->disk = disk;
    free(p);
    return ok;
}
