/* Heliographia — apilado de un video solar con el motor de Planetographia.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "solarstack.h"
#include "enhance.h"
#include "ephem.h"
#include "fits.h"
#include "gettext.h"
#include "header.h"
#include "surface.h"
#include "video.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sas_compat.h"

void hg_stack_opts_default(HgStackOpts *o)
{
    memset(o, 0, sizeof *o);
    o->keep_pct = 50;
    o->ap_arcsec = 50;
    o->enhance = 2;
}

int hg_stack_ap_px(const HgStackOpts *o, double scale)
{
    if (o->ap_px > 0) return o->ap_px;
    if (!(scale > 0) || !(o->ap_arcsec > 0)) return 200;
    int ap = (int)lround(o->ap_arcsec / scale);
    if (ap < 24) ap = 24;     /* menos no deja correlación útil */
    if (ap > 400) ap = 400;
    return ap & ~1;
}

void hg_flip_rows(PmImage *img)
{
    if (!img) return;
    size_t w = (size_t)img->w;
    float *tmp = malloc(w * sizeof *tmp);
    if (!tmp) return;
    for (int c = 0; c < img->nchan; c++) {
        float *p = pm_plane(img, c);
        for (int y = 0; y < img->h / 2; y++) {
            float *a = p + (size_t)y * w, *b = p + (size_t)(img->h - 1 - y) * w;
            memcpy(tmp, a, w * sizeof *tmp);
            memcpy(a, b, w * sizeof *tmp);
            memcpy(b, tmp, w * sizeof *tmp);
        }
    }
    free(tmp);
}

static int write_fits(const char *path, PmImage *img, const HgStackInfo *in, const char *video, const char *what,
                      char *err, size_t errlen)
{
    if (!img->hdr) img->hdr = pm_header_new();
    PmHeader *h = img->hdr;
    if (in->jd > 0) {
        char d[40];
        hg_fmt_iso(in->jd, d, sizeof d, 'T');
        d[19] = 0;   /* sin la Z: el lector de FITS toma el día y la hora */
        pm_header_set_str(h, "DATE-OBS", d, "mitad de los cuadros usados, UT");
    }
    const char *b = sas_last_sep(video);
    pm_header_set_str(h, "SOURCE", b ? b + 1 : video, "video apilado");
    pm_header_set_int(h, "NSTACKED", in->used, "cuadros que entraron en alguna celda");
    pm_header_set_int(h, "NFRAMES", in->total, "cuadros del video");
    pm_header_set_int(h, "APSIZE", in->ap_px, "lado del punto de alineado, px");
    pm_header_set_double(h, "KEEPPCT", in->keep_pct, "el mejor N % en cada celda");
    pm_header_add_history(h, what);
    char msg[256];
    if (pm_fits_write(path, img, -32, msg, sizeof msg) != 0) {
        snprintf(err, errlen, _("no se pudo escribir %s: %s"), path, msg);
        return -1;
    }
    return 0;
}

int hg_stack_video(const char *video, const HgStackOpts *o, double scale, double jd_hint, const char *out_fits,
                   const char *out_noise, const char *out_enh, HgStackInfo *info, PgProgress cb, void *cbd,
                   char *err, size_t errlen)
{
    memset(info, 0, sizeof *info);
    info->bits = -1;
    PgVideo *v = pg_video_open(video, err, errlen);
    if (!v) return -1;
    int n = pg_video_frames(v);
    if (n < 2) { snprintf(err, errlen, _("el video tiene menos de dos cuadros")); pg_video_close(v); return -1; }
    info->video_w = pg_video_width(v);
    info->video_h = pg_video_height(v);
    info->total = n;

    PgParams p;
    pg_params_default(&p);
    pg_params_for_target("Sol", &p);
    p.mode = PG_MODE_SURFACE;
    p.mono = 1;                         /* manchas: solo el brillo */
    if (o->keep_pct > 0) p.keep_pct = o->keep_pct;
    p.ap_size = hg_stack_ap_px(o, scale);
    info->ap_px = p.ap_size;
    info->keep_pct = p.keep_pct;

    PgFrameInfo *fi = calloc((size_t)n, sizeof *fi);
    PgSurface s;
    memset(&s, 0, sizeof s);
    PmImage *st = NULL, *noise = NULL, *enh = NULL;
    int rc = -1;
    if (!fi) { snprintf(err, errlen, _("sin memoria")); goto out; }
    if (pg_surface_analyze(v, &p, fi, &s, cb, cbd, err, errlen) < 0) goto out;
    if (pg_surface_stack(v, &p, fi, &s, &st, &noise, cb, cbd, err, errlen) != 0 || !st) goto out;

    double sj = 0;
    int nj = 0;
    for (int i = 0; i < n; i++) {
        if (!(fi[i].flags & PG_F_USED)) continue;
        info->used++;
        double jd = pg_video_frame_jd(v, i);
        if (isfinite(jd) && jd > 0) { sj += jd; nj++; }
    }
    info->jd = nj ? sj / nj : (isfinite(pg_video_start_jd(v)) && pg_video_start_jd(v) > 0 ? pg_video_start_jd(v) : jd_hint);
    info->w = st->w;
    info->h = st->h;
    if (noise) info->bits = pg_stack_bits(st, noise, info->used, NULL);

    /* Realce para ver: la pista (prudente o al límite) con el ruido medido; antes de dar vuelta da igual. */
    if (o->enhance && out_enh) {
        PgEnhance e;
        PgWaveletHint h;
        pg_enhance_default(&e);
        PgOptics op = { o->aperture_mm, o->focal_mm, o->pixel_um, 0.54 };
        int have_optics = op.aperture_mm > 0 && op.focal_mm > 0 && op.pixel_um > 0;
        if (pg_wavelet_hint(st, noise, have_optics ? &op : NULL, &e.wl, o->enhance >= 2 ? PG_HINT_BOLD : PG_HINT_SAFE, &h) == 0) {
            for (int k = 0; k < PG_WL_LAYERS; k++) { e.gain[k] = h.gain[k]; e.denoise[k] = h.denoise[k]; }
            e.usm_radius = h.usm_radius;
            e.usm_amount = h.usm_amount;
            e.usm_threshold = 0.004;
        }
        enh = pg_enhance_apply(st, &e);
    }

    hg_flip_rows(st);
    hg_flip_rows(noise);
    hg_flip_rows(enh);
    if (write_fits(out_fits, st, info, video, "Heliographia: apilado de superficie (motor de Planetographia)", err,
                   errlen) != 0)
        goto out;
    if (out_noise && noise && write_fits(out_noise, noise, info, video, "Heliographia: medio apilado de ruido", err,
                                         errlen) != 0)
        goto out;
    if (out_enh && enh && write_fits(out_enh, enh, info, video, o->enhance >= 2 ? "Heliographia: realce al limite, solo para ver" : "Heliographia: realce prudente, solo para ver", err,
                                     errlen) != 0)
        goto out;
    rc = 0;
out:
    pm_image_free(st);
    pm_image_free(noise);
    pm_image_free(enh);
    pg_surface_free(&s);
    free(fi);
    pg_video_close(v);
    return rc;
}
