/* Planetographia — apilado de superficie con puntos de alineado. GPL v3 o posterior. */
#include "surface.h"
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

static int pow2_le(int v)
{
    int n = 1;
    while (n * 2 <= v) n *= 2;
    return n;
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

static int frame_luminance(PgVideo *v, int i, float *frame, float *lum, char *msg, size_t msglen)
{
    if (pg_video_read(v, i, frame, msg, msglen)) return -1;
    pg_luminance(frame, pg_video_width(v), pg_video_height(v), pg_video_channels(v), lum);
    return 0;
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
    int w2 = w / 2, h2 = h / 2, w4 = w2 / 2, h4 = h2 / 2;
    float *frame = malloc(sizeof(float) * np * nch), *lum = malloc(sizeof(float) * np);
    float *d2 = malloc(sizeof(float) * (size_t)w2 * h2), *d4 = malloc(sizeof(float) * (size_t)w4 * h4);
    int ng = pow2_le((int)(0.7 * (w4 < h4 ? w4 : h4)));
    if (ng > 512) ng = 512;
    float *gref = malloc(sizeof(float) * (size_t)ng * ng), *gwin = malloc(sizeof(float) * (size_t)ng * ng);
    if (!s->q || !s->flat || !s->cflat || !frame || !lum || !d2 || !d4 || !gref || !gwin) {
        snprintf(msg, msglen, _("sin memoria"));
        free(frame); free(lum); free(d2); free(d4); free(gref); free(gwin);
        pg_surface_free(s);
        return -1;
    }
    int first = p->first > 0 ? p->first : 0, last = p->last >= 0 && p->last < n ? p->last : n - 1;
    double gx = 0, gy = 0;   /* el corrimiento del cuadro anterior: la ventana lo sigue */
    int ret = 0, have_ref = 0;
    for (int i = 0; i < n; i++) {
        PgFrameInfo *f = &fi[i];
        unsigned char user = f->flags & PG_F_USER;
        memset(f, 0, sizeof *f);
        f->flags = user;
        if (i < first || i > last) { f->flags |= PG_F_EMPTY; continue; }
        if (cb && cb(i - first, last - first + 1, _("Midiendo los cuadros…"), cbd)) { ret = -1; snprintf(msg, msglen, _("cancelado")); break; }
        if (frame_luminance(v, i, frame, lum, msg, msglen)) { ret = -1; break; }
        down2(lum, w, h, d2);
        down2(d2, w2, h2, d4);
        int cx4 = w4 / 2 - ng / 2, cy4 = h4 / 2 - ng / 2;
        if (!have_ref) {
            window(d4, w4, h4, cx4, cy4, ng, gref);
            /* Brillo mediano y celdas sin detalle (más oscuras que la mitad de la mediana: fuera del disco). */
            /* Brillo mediano (sobre una muestra) y celdas sin detalle: más oscuras que ap_min_bright × la
             * mediana (fuera del disco, cielo). */
            size_t m4 = (size_t)w4 * h4, ns = m4 / 7 + 1, k = 0;
            float *tmp = malloc(sizeof(float) * ns);
            if (tmp) {
                for (size_t q = 0; q < m4 && k < ns; q += 7) tmp[k++] = d4[q];
                qsort(tmp, k, sizeof(float), cmp_float_asc);
                s->median = tmp[k / 2];
                free(tmp);
            }
            double mb = p->ap_min_bright > 0 ? p->ap_min_bright : 0.5;
            for (int t = 0; t < s->nt; t++) {
                int x, y;
                pg_surface_cell(s, t, &x, &y);
                double mean;
                cell_q(d2, w2, h2, x / 2.0, y / 2.0, ap / 4, &mean);
                s->flat[t] = mean < mb * s->median;
            }
            for (int c = 0; c < s->nc; c++) {
                int x, y;
                pg_surface_ap(s, c, &x, &y);
                double mean;
                cell_q(d2, w2, h2, x / 2.0, y / 2.0, ap / 4, &mean);
                s->cflat[c] = mean < mb * s->median;
            }
            have_ref = 1;
        } else {
            window(d4, w4, h4, cx4 + (int)floor(gx / 4 + 0.5), cy4 + (int)floor(gy / 4 + 0.5), ng, gwin);
            double dx, dy, pk;
            if (!pg_phase_shift(gref, gwin, ng, &dx, &dy, &pk)) {
                gx = 4 * (floor(gx / 4 + 0.5) + dx);
                gy = 4 * (floor(gy / 4 + 0.5) + dy);
                f->peak = (float)pk;
                if (pk < 6) f->flags |= PG_F_BADALIGN;
            }
        }
        f->dx = (float)gx;
        f->dy = (float)gy;
        f->cx = (float)(w / 2.0 + gx);
        f->cy = (float)(h / 2.0 + gy);
        double qs = 0, bs = 0;
        int nq = 0;
        float *qt = s->q + (size_t)i * s->nt;
        for (int t = 0; t < s->nt; t++) {
            int x, y;
            pg_surface_cell(s, t, &x, &y);
            double mean, q = cell_q(d2, w2, h2, (x + gx) / 2.0, (y + gy) / 2.0, ap / 4, &mean);
            qt[t] = (float)q;
            if (!s->flat[t]) { qs += q; bs += mean; nq++; }
        }
        f->q = (float)(nq ? qs / nq : 0);
        f->bright = (float)(nq ? bs / nq : 0);
        f->diam = (float)(w > h ? w : h);
        if (nq == 0 || f->bright < 0.2 * s->median) f->flags |= PG_F_EMPTY;
    }
    if (cb) cb(1, 1, "", cbd);
    free(frame); free(lum); free(d2); free(d4); free(gref); free(gwin);
    if (ret) { pg_surface_free(s); return -1; }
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

int pg_surface_stack(PgVideo *v, const PgParams *p, PgFrameInfo *fi, const PgSurface *s, PmImage **out,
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
    for (int t = 0; t < s->nt; t++) {
        if (s->flat[t]) {
            for (int i = 0; i < n; i++) sel[(size_t)i * s->nt + t] = (fi[i].flags & PG_F_USED) != 0;
            continue;
        }
        int m = 0;
        for (int i = 0; i < n; i++) if (!(fi[i].flags & (PG_F_EMPTY | PG_F_USER))) col[m++] = s->q[(size_t)i * s->nt + t];
        if (!m) continue;
        qsort(col, m, sizeof(float), cmp_float_desc);
        float thr = col[(kt < m ? kt : m) - 1];
        for (int i = 0; i < n; i++)
            if (!(fi[i].flags & (PG_F_EMPTY | PG_F_USER)) && s->q[(size_t)i * s->nt + t] >= thr) sel[(size_t)i * s->nt + t] = 1;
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
            if (frame_luminance(v, i, frame, lum, msg, msglen)) { ret = -1; break; }
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) {
                    float val = bilin(lum, w, h, x + fi[i].dx, y + fi[i].dy);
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
    }
    int used = 0, cnt = 0;
    for (int i = 0; i < n && !ret; i++) {
        int any = 0;
        for (int t = 0; t < s->nt; t++) if (sel[(size_t)i * s->nt + t]) { any = 1; break; }
        fi[i].flags &= ~PG_F_USED;
        if (!any) continue;
        if (cb && cb(i, n, _("Alineando por puntos y apilando…"), cbd)) { ret = -1; snprintf(msg, msglen, _("cancelado")); break; }
        if (frame_luminance(v, i, frame, lum, msg, msglen)) { ret = -1; break; }
        down2(lum, w, h, d2);
        down2(d2, w2, h2, d4);
        /* Corrimiento de cada punto de alineado: el global, corregido por la correlación reducida y LK. */
        double pks = 0;
        int npk = 0;
        for (int c = 0; c < s->nc; c++) {
            sx[c] = fi[i].dx;
            sy[c] = fi[i].dy;
            if (s->cflat[c]) continue;
            int x, y;
            pg_surface_ap(s, c, &x, &y);
            int rx = (int)floor(x / 4.0 - nw / 2.0 + 0.5), ry = (int)floor(y / 4.0 - nw / 2.0 + 0.5);
            int fx = rx + (int)floor(fi[i].dx / 4 + 0.5), fy = ry + (int)floor(fi[i].dy / 4 + 0.5);
            window(r4, w4, h4, rx, ry, nw, wa);
            window(d4, w4, h4, fx, fy, nw, wb);
            double dx, dy, pk;
            if (pg_phase_shift(wa, wb, nw, &dx, &dy, &pk)) continue;
            double tx = 4.0 * (fx - rx + dx), ty = 4.0 * (fy - ry + dy);
            if (pk < 5 || fabs(tx - fi[i].dx) > ap / 3.0 || fabs(ty - fi[i].dy) > ap / 3.0) continue;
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
                    for (int ch = 0; ch < nch; ch++) acc[(size_t)ch * np + o] += wt * patch[(size_t)ch * ap * ap + q];
                    wacc[o] += (float)wt;
                    if (hs) { hs[o] += (float)(wt * pl[q]); hs[np + o] += (float)wt; }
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
