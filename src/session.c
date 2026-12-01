/* Heliographia — operaciones sobre una observación.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "session.h"
#include "frameimg.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

double hg_ref_radius(const HgObs *o)
{
    double r = hg_obs_radius_px(o);
    if (r > 0) return r;
    /* Sin escala conocida (afocal): el ajuste libre con el arco más largo. */
    double best = 0, span = 0;
    for (int i = 0; i < o->nframes; i++)
        if (o->frames[i].placement == HG_PLACE_LIMB && o->frames[i].span_deg > span) {
            span = o->frames[i].span_deg;
            best = o->frames[i].r;
        }
    return best;
}

int hg_place_by_limb(HgObs *o, int idx, const PmImage *img, int fixed, HgLimbFit *fit)
{
    if (o->sealed || idx < 0 || idx >= o->nframes) return 0;
    double R = fixed ? hg_obs_radius_px(o) : 0;
    if (!hg_limb_fit(img, R, fit)) return 0;
    HgFrame *fr = &o->frames[idx];
    double ou = 0, ov = 0;
    int had = fr->placement != HG_PLACE_NONE && fr->r > 0;
    if (had) { ou = fr->cx; ov = fr->cy; }
    double oldr = fr->r;
    fr->placement = HG_PLACE_LIMB;
    fr->cx = fit->cx;
    fr->cy = fit->cy;
    fr->r = fit->r;
    fr->rms = fit->rms;
    fr->span_deg = fit->span_deg;
    fr->npoints = fit->ninliers;
    /* Las manchas marcadas desde este cuadro siguen al cuadro. */
    for (int i = 0; i < o->nspots; i++) {
        HgSpot *s = &o->spots[i];
        if (s->frame != idx || !had) continue;
        double x = ou + s->u * oldr, y = ov + s->v * oldr;
        s->u = (x - fr->cx) / fr->r;
        s->v = (y - fr->cy) / fr->r;
    }
    return 1;
}

int hg_import_file(HgObs *o, const char *path, int fixed, HgLimbFit *fit, char *err, size_t errlen)
{
    PmImage *img;
    HgFrameInfo info;
    memset(fit, 0, sizeof *fit);
    if (hg_frame_load(path, &img, &info, err, errlen) != 0) return -1;
    int idx = hg_obs_add_frame(o, path, info.w, info.h, info.jd, info.focal_mm, info.pixel_um, err, errlen);
    if (idx >= 0) {
        if (!hg_place_by_limb(o, idx, img, fixed, fit)) {
            /* Sin limbo: queda sin ubicar hasta ubicarlo a mano (o por manchas, 0.2). */
            HgFrame *fr = &o->frames[idx];
            fr->placement = HG_PLACE_NONE;
            fr->r = hg_ref_radius(o);
            fr->cx = info.w / 2.0;
            fr->cy = info.h / 2.0;
        }
        GdkPixbuf *pb = hg_frame_thumb(img, HG_FRAME_THUMB);
        if (pb) { hg_frame_thumb_store(o->dir, path, pb); g_object_unref(pb); }
    }
    pm_image_free(img);
    return idx;
}

int hg_frame_to_disk(const HgObs *o, int idx, double x, double y, double *u, double *v)
{
    if (idx < 0 || idx >= o->nframes) return 0;
    const HgFrame *fr = &o->frames[idx];
    if (!(fr->r > 0)) return 0;
    *u = (x - fr->cx) / fr->r;
    *v = (y - fr->cy) / fr->r;
    return 1;
}

void hg_disk_to_frame(const HgObs *o, int idx, double u, double v, double *x, double *y)
{
    const HgFrame *fr = &o->frames[idx];
    *x = fr->cx + u * fr->r;
    *y = fr->cy + v * fr->r;
}

/* ---------- dibujo del disco ---------- */

static const double PALETTE[][3] = {
    { 0.80, 0.15, 0.10 }, { 0.10, 0.35, 0.75 }, { 0.10, 0.55, 0.20 }, { 0.60, 0.20, 0.65 },
    { 0.85, 0.50, 0.05 }, { 0.05, 0.55, 0.60 }, { 0.55, 0.35, 0.15 }, { 0.75, 0.20, 0.45 },
};

static void group_color(const HgObs *o, int gid, double c[3])
{
    const HgGroup *g = NULL;
    for (int i = 0; i < o->ngroups; i++) if (o->groups[i].id == gid) g = &o->groups[i];
    int k = g ? (g->number - 1) % 8 : 0;
    if (k < 0) k = 0;
    memcpy(c, PALETTE[k], sizeof PALETTE[k]);
}

void hg_draw_disk(cairo_t *cr, double x0, double y0, double rad, const HgObs *o, const HgDiskStyle *st)
{
    cairo_save(cr);
    /* disco */
    cairo_arc(cr, x0, y0, rad, 0, 2 * M_PI);
    if (st->paper) cairo_set_source_rgb(cr, 1.0, 0.995, 0.97);
    else cairo_set_source_rgb(cr, 0.96, 0.95, 0.92);
    cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, 0.1, 0.1, 0.1);
    cairo_set_line_width(cr, fmax(0.8, rad / 250));
    cairo_stroke(cr);
    /* ejes de la imagen (la orientación heliográfica llega en la 0.3) */
    if (rad > 60) {
        double d[] = { 3, 3 };
        cairo_set_dash(cr, d, 2, 0);
        cairo_set_line_width(cr, 0.6);
        cairo_set_source_rgba(cr, 0.3, 0.3, 0.3, 0.5);
        cairo_move_to(cr, x0 - rad, y0); cairo_line_to(cr, x0 + rad, y0);
        cairo_move_to(cr, x0, y0 - rad); cairo_line_to(cr, x0, y0 + rad);
        cairo_stroke(cr);
        cairo_set_dash(cr, NULL, 0, 0);
    }
    /* contornos de los cuadros */
    if (st->footprints) {
        cairo_save(cr);
        cairo_rectangle(cr, x0 - 1.15 * rad, y0 - 1.15 * rad, 2.3 * rad, 2.3 * rad);
        cairo_clip(cr);
        for (int i = 0; i < o->nframes; i++) {
            const HgFrame *fr = &o->frames[i];
            if (!(fr->r > 0)) continue;
            double u0 = (0 - fr->cx) / fr->r, u1 = (fr->w - fr->cx) / fr->r;
            double v0 = (0 - fr->cy) / fr->r, v1 = (fr->h - fr->cy) / fr->r;
            cairo_rectangle(cr, x0 + u0 * rad, y0 - v1 * rad, (u1 - u0) * rad, (v1 - v0) * rad);
            double d[] = { 5, 3 };
            cairo_set_dash(cr, d, fr->placement == HG_PLACE_LIMB ? 0 : 2, 0);
            if (i == st->current_frame) { cairo_set_source_rgba(cr, 0.90, 0.45, 0.0, 0.95); cairo_set_line_width(cr, 2); }
            else if (fr->placement == HG_PLACE_NONE) { cairo_set_source_rgba(cr, 0.8, 0.1, 0.1, 0.7); cairo_set_line_width(cr, 1); }
            else { cairo_set_source_rgba(cr, 0.15, 0.30, 0.70, 0.55); cairo_set_line_width(cr, 1); }
            cairo_stroke(cr);
        }
        cairo_set_dash(cr, NULL, 0, 0);
        cairo_restore(cr);
    }
    /* manchas */
    double ru = fmax(1.6, rad * 0.011);
    for (int i = 0; i < o->nspots; i++) {
        const HgSpot *s = &o->spots[i];
        double sx = x0 + s->u * rad, sy = y0 - s->v * rad, c[3] = { 0, 0, 0 };
        if (!st->paper) group_color(o, s->group, c);
        cairo_set_source_rgb(cr, c[0], c[1], c[2]);
        switch (s->type) {
        case HG_SPOT_UMBRA: cairo_arc(cr, sx, sy, ru, 0, 2 * M_PI); cairo_fill(cr); break;
        case HG_SPOT_PORE: cairo_arc(cr, sx, sy, ru * 0.55, 0, 2 * M_PI); cairo_fill(cr); break;
        default:
            cairo_set_line_width(cr, 0.8);
            cairo_arc(cr, sx, sy, ru * 1.9, 0, 2 * M_PI);
            cairo_stroke(cr);
        }
        if (s->id == st->selected_spot) {
            cairo_set_line_width(cr, 1.5);
            cairo_set_source_rgb(cr, 0.95, 0.6, 0.0);
            cairo_arc(cr, sx, sy, ru * 2.6, 0, 2 * M_PI);
            cairo_stroke(cr);
        }
    }
    /* números de los grupos */
    if (st->labels) {
        double fs = fmax(9, rad * 0.045);
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
        cairo_set_font_size(cr, fs);
        for (int i = 0; i < o->ngroups; i++) {
            const HgGroup *g = &o->groups[i];
            double su = 0, sv = 0, maxv = -9;
            int n = 0;
            for (int j = 0; j < o->nspots; j++)
                if (o->spots[j].group == g->id) { su += o->spots[j].u; sv += o->spots[j].v; n++; if (o->spots[j].v > maxv) maxv = o->spots[j].v; }
            if (!n) continue;
            char t[16];
            snprintf(t, sizeof t, "%d", g->number);
            double c[3] = { 0, 0, 0 };
            if (!st->paper) group_color(o, g->id, c);
            double lx = x0 + su / n * rad + ru * 2, ly = y0 - maxv * rad - ru * 2.2;
            if (g->id == st->active_group) {
                cairo_text_extents_t te;
                cairo_text_extents(cr, t, &te);
                cairo_set_source_rgba(cr, 1, 0.85, 0.3, 0.9);
                cairo_rectangle(cr, lx - 2, ly - te.height - 2, te.x_advance + 4, te.height + 4);
                cairo_fill(cr);
            }
            cairo_set_source_rgb(cr, c[0], c[1], c[2]);
            cairo_move_to(cr, lx, ly);
            cairo_show_text(cr, t);
        }
    }
    cairo_restore(cr);
}

static void write_png(const HgObs *o, const char *name, int size, int labels)
{
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, size, size);
    cairo_t *cr = cairo_create(s);
    cairo_set_source_rgb(cr, 0.957, 0.937, 0.882);
    cairo_paint(cr);
    HgDiskStyle st = { 0, -1, 0, 0, labels, 1 };
    hg_draw_disk(cr, size / 2.0, size / 2.0, size * 0.46, o, &st);
    cairo_destroy(cr);
    char p[1200];
    snprintf(p, sizeof p, "%s/%s", o->dir, name);
    cairo_surface_write_to_png(s, p);
    cairo_surface_destroy(s);
}

void hg_write_disk_images(const HgObs *o)
{
    write_png(o, "thumb.png", HG_THUMB, 0);
    write_png(o, "disk.png", 1024, 1);
}

int hg_save(HgObs *o, char *err, size_t errlen)
{
    if (hg_obs_save(o, err, errlen) != 0) return -1;
    hg_write_disk_images(o);
    return 0;
}
