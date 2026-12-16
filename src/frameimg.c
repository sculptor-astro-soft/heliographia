/* Heliographia — lectura de cuadros y miniaturas.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "frameimg.h"
#include "../core/fits.h"
#include "../core/load.h"
#include "../core/stats.h"
#include "../core/video.h"
#include "i18n.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "../core/sas_compat.h"

static PmImage *to_luma(PmImage *img)
{
    if (img->nchan == 1) return img;
    PmImage *m = pm_image_new(img->w, img->h, 1);
    if (!m) { pm_image_free(img); return NULL; }
    size_t n = (size_t)img->w * img->h;
    const float *r = pm_plane(img, 0), *g = pm_plane(img, 1), *b = pm_plane(img, 2);
    for (size_t i = 0; i < n; i++) m->data[i] = 0.25f * r[i] + 0.5f * g[i] + 0.25f * b[i];
    m->hdr = img->hdr;
    img->hdr = NULL;
    pm_image_set_path(m, img->path);
    pm_image_free(img);
    return m;
}

static PmImage *from_pixbuf(GdkPixbuf *pb)
{
    int w = gdk_pixbuf_get_width(pb), h = gdk_pixbuf_get_height(pb);
    int nc = gdk_pixbuf_get_n_channels(pb), rs = gdk_pixbuf_get_rowstride(pb);
    const guchar *px = gdk_pixbuf_get_pixels(pb);
    PmImage *img = pm_image_new(w, h, 1);
    if (!img) return NULL;
    for (int y = 0; y < h; y++) {
        const guchar *row = px + (size_t)(h - 1 - y) * rs;   /* fila 0 abajo */
        float *o = img->data + (size_t)y * w;
        for (int x = 0; x < w; x++) {
            const guchar *p = row + x * nc;
            o[x] = nc >= 3 ? 0.25f * p[0] + 0.5f * p[1] + 0.25f * p[2] : p[0];
        }
    }
    return img;
}

int hg_frame_load(const char *path, PmImage **out, HgFrameInfo *info, char *err, size_t errlen)
{
    memset(info, 0, sizeof *info);
    *out = NULL;
    PmImage *img = NULL;
    char msg[256] = "";
    if (pm_fits_probe(path)) {
        if (pm_load(path, &img, msg, sizeof msg) != PM_OK || !img) {
            snprintf(err, errlen, "%s", msg[0] ? msg : _("no se pudo leer el FITS"));
            return -1;
        }
    } else {
        GError *ge = NULL;
        GdkPixbuf *pb = gdk_pixbuf_new_from_file(path, &ge);
        if (!pb) {
            /* BMP de secuencias planetarias: el lector de Photometria. */
            if (pm_load(path, &img, msg, sizeof msg) != PM_OK || !img) {
                snprintf(err, errlen, "%s", ge ? ge->message : _("formato no reconocido"));
                if (ge) g_error_free(ge);
                return -1;
            }
        } else {
            img = from_pixbuf(pb);
            g_object_unref(pb);
            if (!img) { snprintf(err, errlen, _("sin memoria")); return -1; }
            pm_image_set_path(img, path);
        }
        if (ge) g_error_free(ge);
    }
    img = to_luma(img);
    if (!img) { snprintf(err, errlen, _("sin memoria")); return -1; }
    info->w = img->w;
    info->h = img->h;
    if (img->hdr) {
        double v, bin = 1;
        info->jd = pm_header_jd_mid(img->hdr, 0);
        if (!(info->jd > 0)) info->jd = 0;
        if (pm_header_get_double(img->hdr, "FOCALLEN", &v) && v > 0) info->focal_mm = v;
        if (pm_header_get_double(img->hdr, "XBINNING", &v) && v >= 1) bin = v;
        if (pm_header_get_double(img->hdr, "XPIXSZ", &v) && v > 0) info->pixel_um = v * bin;
        else if (pm_header_get_double(img->hdr, "PIXSIZE1", &v) && v > 0) info->pixel_um = v * bin;
    }
    *out = img;
    return 0;
}

GdkPixbuf *hg_frame_thumb(const PmImage *img, int size)
{
    double p[2] = { 0.5, 99.9 }, r[2];
    pm_percentiles(img, 0, p, r, 2);
    if (!(r[1] > r[0])) { r[0] = 0; r[1] = 1; }
    double s = (double)size / (img->w > img->h ? img->w : img->h);
    int tw = (int)(img->w * s + 0.5), th = (int)(img->h * s + 0.5);
    if (tw < 1) tw = 1;
    if (th < 1) th = 1;
    GdkPixbuf *pb = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, tw, th);
    if (!pb) return NULL;
    int rs = gdk_pixbuf_get_rowstride(pb);
    guchar *px = gdk_pixbuf_get_pixels(pb);
    for (int y = 0; y < th; y++)
        for (int x = 0; x < tw; x++) {
            /* promedio de la caja que cubre el píxel de la miniatura */
            int x0 = (int)(x / s), x1 = (int)((x + 1) / s), y0 = (int)((th - 1 - y) / s), y1 = (int)((th - y) / s);
            if (x1 > img->w) x1 = img->w;
            if (y1 > img->h) y1 = img->h;
            int step = (x1 - x0) / 6 + 1;
            double acc = 0;
            int n = 0;
            for (int yy = y0; yy < y1; yy += step)
                for (int xx = x0; xx < x1; xx += step) {
                    float v = img->data[(size_t)yy * img->w + xx];
                    if (v == v) { acc += v; n++; }
                }
            double t = n ? (acc / n - r[0]) / (r[1] - r[0]) : 0;
            guchar c = (guchar)(255 * fmin(1, fmax(0, t)));
            guchar *q = px + (size_t)y * rs + x * 3;
            q[0] = q[1] = q[2] = c;
        }
    return pb;
}

static void cache_path(const char *obsdir, const char *path, char *out, size_t n)
{
    unsigned long h = 5381;
    for (const char *p = path; *p; p++) h = h * 33 + (unsigned char)*p;
    const char *base = sas_last_sep(path);
    snprintf(out, n, "%s/cache/%08lx-%.60s.png", obsdir, h & 0xffffffffUL, base ? base + 1 : path);
}

GdkPixbuf *hg_frame_thumb_cached(const char *obsdir, const char *path, int size)
{
    char p[1400];
    cache_path(obsdir, path, p, sizeof p);
    return gdk_pixbuf_new_from_file_at_size(p, size, size, NULL);
}

void hg_frame_thumb_store(const char *obsdir, const char *path, GdkPixbuf *pb)
{
    char dir[1100], p[1400];
    snprintf(dir, sizeof dir, "%s/cache", obsdir);
    mkdir(obsdir, 0755);
    mkdir(dir, 0755);
    cache_path(obsdir, path, p, sizeof p);
    gdk_pixbuf_save(pb, p, "png", NULL, NULL);
}

int hg_seq_loader(const char *path, PmImage **out, char *msg, size_t msglen)
{
    *out = NULL;
    GError *e = NULL;
    GdkPixbuf *pb = gdk_pixbuf_new_from_file(path, &e);
    if (!pb) {
        snprintf(msg, msglen, _("no se pudo leer %s: %s"), path, e ? e->message : "");
        if (e) g_error_free(e);
        return PM_ERR_FMT;
    }
    int w = gdk_pixbuf_get_width(pb), h = gdk_pixbuf_get_height(pb), nc = gdk_pixbuf_get_n_channels(pb);
    int rs = gdk_pixbuf_get_rowstride(pb);
    const guchar *px = gdk_pixbuf_get_pixels(pb);
    int gray = 1;
    for (int y = 0; y < h && gray; y += 3)
        for (int x = 0; x < w; x += 3) {
            const guchar *q = px + (size_t)y * rs + x * nc;
            if (nc >= 3 && (q[0] != q[1] || q[1] != q[2])) { gray = 0; break; }
        }
    PmImage *img = pm_image_new(w, h, gray ? 1 : 3);
    if (!img) { g_object_unref(pb); snprintf(msg, msglen, _("sin memoria")); return PM_ERR_MEM; }
    size_t np = (size_t)w * h;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const guchar *q = px + (size_t)y * rs + x * nc;
            size_t k = (size_t)y * w + x;
            if (gray) img->data[k] = q[0];
            else for (int c = 0; c < 3; c++) img->data[c * np + k] = q[c];
        }
    pm_image_set_path(img, path);
    g_object_unref(pb);
    *out = img;
    return PM_OK;
}

void hg_frame_init(void)
{
    pg_video_set_loader(hg_seq_loader);
}
