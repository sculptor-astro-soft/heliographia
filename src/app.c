/* Heliographia — ventana principal.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 *
 * Izquierda: fichas de las observaciones y cuadros de la abierta.
 * Centro: el cuadro actual (1) o el disco reconstruido (2).
 * Derecha: limbo, imagen, grupos y totales. Abajo: información.
 */
#include "app.h"
#include "cli.h"
#include "frameimg.h"
#include "session.h"
#include "version.h"
#include "splash.h"
#include "app_icon.h"
#include "splash_img.h"
#include "../core/ephem.h"
#include "i18n.h"
#include "sculptor_icons.h"
#include "hg_icons.h"

#include <gdk/gdkkeysyms.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../core/sas_compat.h"

#ifndef DATADIR
#define DATADIR "/usr/local/share/heliographia"
#endif

enum { CARD_PIX, CARD_TEXT, CARD_DIR, CARD_N };
enum { FR_PIX, FR_TEXT, FR_INDEX, FR_N };
enum { GR_ID, GR_TEXT, GR_N };

static const char *MONTHS[] = { "enero", "febrero", "marzo", "abril", "mayo", "junio", "julio", "agosto",
                                "septiembre", "octubre", "noviembre", "diciembre" };

static void refresh_frames(App *a);
static void refresh_side(App *a);
static void update_card(App *a);
static void set_frame(App *a, int idx);

/* El cuadro en memoria y lo que se ve de él. */
static void free_frame(App *a)
{
    if (a->disp) { pm_image_free(a->disp); a->disp = NULL; }
    if (a->img) { pm_image_free(a->img); a->img = NULL; }
}

static const PmImage *shown(const App *a)
{
    return a->disp ? a->disp : a->img;
}

/* ---------- configuración ---------- */

static char *config_path(void)
{
    return g_build_filename(g_get_user_config_dir(), "heliographia", "config", NULL);
}

static void config_load(App *a)
{
    GKeyFile *k = g_key_file_new();
    char *p = config_path();
    snprintf(a->observer, sizeof a->observer, "%s", g_get_real_name());
    if (g_key_file_load_from_file(k, p, G_KEY_FILE_NONE, NULL)) {
        char *s = g_key_file_get_string(k, "general", "observer", NULL);
        if (s) { snprintf(a->observer, sizeof a->observer, "%s", s); g_free(s); }
        a->classic_theme = g_key_file_get_boolean(k, "general", "classic_theme", NULL);
        a->group_by = g_key_file_get_integer(k, "general", "group_by", NULL);
    }
    g_free(p);
    g_key_file_free(k);
}

void app_config_save(App *a)
{
    GKeyFile *k = g_key_file_new();
    char *p = config_path();
    char *dir = g_path_get_dirname(p);
    g_mkdir_with_parents(dir, 0755);
    g_key_file_set_string(k, "general", "observer", a->observer);
    g_key_file_set_boolean(k, "general", "classic_theme", a->classic_theme);
    g_key_file_set_integer(k, "general", "group_by", a->group_by);
    char *data = g_key_file_to_data(k, NULL, NULL);
    g_file_set_contents(p, data, -1, NULL);
    g_free(data);
    g_free(dir);
    g_free(p);
    g_key_file_free(k);
}

/* ---------- utilidades ---------- */

static void status(App *a, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void status(App *a, const char *fmt, ...)
{
    char s[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    gtk_label_set_text(GTK_LABEL(a->info_label), s);
}

static void pump(void)
{
    while (gtk_events_pending()) gtk_main_iteration_do(FALSE);
}

static const char *base_name(const char *p)
{
    const char *b = sas_last_sep(p);
    return b ? b + 1 : p;
}

static int editable(App *a)
{
    return a->obs && !a->obs->sealed;
}

static void update_mode(App *a)
{
    char s[200] = "";
    if (a->obs && a->obs->sealed) snprintf(s, sizeof s, _("Sellada: solo se agregan notas (A)"));
    else if (a->mark && a->view == VIEW_FRAME)
        snprintf(s, sizeof s, _("MARCAR — clic: umbra · Mayús+clic: poro · clic derecho: borrar%s"),
                 a->active_group < 0 ? _(" · próximo clic: grupo nuevo") : "");
    else if (a->view == VIEW_DISK) snprintf(s, sizeof s, _("Disco — arrastrá un cuadro sin limbo para ubicarlo"));
    gtk_label_set_text(GTK_LABEL(a->mode_label), s);
    if (a->mark_btn) {
        int on = a->mark && a->view == VIEW_FRAME;
        if (gtk_toggle_tool_button_get_active(GTK_TOGGLE_TOOL_BUTTON(a->mark_btn)) != on) {
            a->filling++;
            gtk_toggle_tool_button_set_active(GTK_TOGGLE_TOOL_BUTTON(a->mark_btn), on);
            a->filling--;
        }
    }
}

void app_changed(App *a)
{
    if (!a->obs) return;
    char err[256];
    hg_obs_drop_empty_groups(a->obs);
    if (a->active_group > 0 && !hg_obs_group(a->obs, a->active_group)) a->active_group = 0;
    if (hg_save(a->obs, err, sizeof err) != 0) hg_message(a, GTK_MESSAGE_ERROR, _("No se pudo guardar: %s"), err);
    update_card(a);
    refresh_side(a);
    gtk_widget_queue_draw(a->area);
}

/* ---------- fichas ---------- */

typedef struct {
    char  *dir, *key, *text;
    GdkPixbuf *pix;
} CardRow;

static char *card_text(const HgObs *o)
{
    int g, f, y, mo, dd, h, mi;
    double s;
    hg_obs_count(o, &g, &f);
    hg_cal(o->jd + 0.5 / 86400.0, &y, &mo, &dd, &h, &mi, &s);
    char *name = g_markup_escape_text(o->instr.name, -1);
    char rs[40];
    if (hg_band_photosphere(o->instr.band)) snprintf(rs, sizeof rs, "R %.0f", hg_obs_r(o));
    else snprintf(rs, sizeof rs, "%s", hg_band_name(o->instr.band));
    char *t = g_strdup_printf("<b>%02d-%s %02d:%02d</b>%s\n<small>%s</small>\n%s · g %d · f %d%s", dd,
                              MONTHS[(mo + 11) % 12], h, mi, o->sealed ? "  \xf0\x9f\x94\x92" : "", name, rs, g, f,
                              o->nframes ? "" : _(" · sin cuadros"));
    g_free(name);
    return t;
}

static GdkPixbuf *card_pix(const char *dir)
{
    char *tp = g_build_filename(dir, "thumb.png", NULL);
    GdkPixbuf *pb = gdk_pixbuf_new_from_file_at_size(tp, 64, 64, NULL);
    g_free(tp);
    return pb;
}

/* Actualiza solo la ficha de la observación abierta (sin releer todas). */
static gboolean update_card_row(GtkTreeModel *m, GtkTreePath *p, GtkTreeIter *it, gpointer data)
{
    (void)p;
    App *a = data;
    char *dir = NULL;
    gtk_tree_model_get(m, it, CARD_DIR, &dir, -1);
    int hit = dir && a->obs && !strcmp(dir, a->obs->dir);
    if (hit) {
        char *t = card_text(a->obs);
        GdkPixbuf *pb = card_pix(dir);
        gtk_tree_store_set(GTK_TREE_STORE(m), it, CARD_TEXT, t, CARD_PIX, pb, -1);
        g_free(t);
        if (pb) g_object_unref(pb);
    }
    g_free(dir);
    return hit;
}

static void update_card(App *a)
{
    gtk_tree_model_foreach(GTK_TREE_MODEL(a->cards), update_card_row, a);
}

void app_refresh_cards(App *a)
{
    a->filling = 1;
    gtk_tree_store_clear(a->cards);
    int n;
    char **v = hg_obs_list(hg_data_dir(), &n);
    CardRow *rows = g_new0(CardRow, n > 0 ? n : 1);
    for (int i = 0; i < n; i++) {
        char err[256];
        HgObs *o = hg_obs_load(v[i], err, sizeof err);
        rows[i].dir = g_strdup(v[i]);
        if (!o) { rows[i].key = g_strdup(_("(ilegibles)")); rows[i].text = g_strdup(base_name(v[i])); continue; }
        int y, mo, dd, h, mi;
        double s;
        hg_cal(o->jd + 0.5 / 86400.0, &y, &mo, &dd, &h, &mi, &s);
        HgSunEphem e;
        hg_sun_ephem(o->jd, &e);
        switch (a->group_by) {
        case GROUP_BY_INSTRUMENT: rows[i].key = g_strdup(o->instr.name[0] ? o->instr.name : o->instrument); break;
        case GROUP_BY_BAND: rows[i].key = g_strdup(hg_band_name(o->instr.band)); break;
        case GROUP_BY_CARRINGTON: rows[i].key = g_strdup_printf(_("Rotación %d"), e.carrington); break;
        default: rows[i].key = g_strdup_printf("%s %d", MONTHS[(mo + 11) % 12], y);
        }
        rows[i].text = card_text(o);
        rows[i].pix = card_pix(v[i]);
        hg_obs_free(o);
    }
    /* Un padre por clave, en el orden en que aparece cada una. */
    GtkTreeIter sel;
    int has_sel = 0;
    for (int i = 0; i < n; i++) {
        if (!rows[i].key) continue;
        GtkTreeIter parent;
        char *key = rows[i].key;
        gtk_tree_store_append(a->cards, &parent, NULL);
        char *ek = g_markup_escape_text(key, -1);
        int count = 0;
        for (int j = i; j < n; j++) if (rows[j].key && !strcmp(rows[j].key, key)) count++;
        char *pt = g_strdup_printf("<b>%s</b>  <small>(%d)</small>", ek, count);
        gtk_tree_store_set(a->cards, &parent, CARD_TEXT, pt, -1);
        g_free(pt);
        g_free(ek);
        for (int j = i; j < n; j++) {
            if (!rows[j].key || strcmp(rows[j].key, key)) continue;
            GtkTreeIter it;
            gtk_tree_store_append(a->cards, &it, &parent);
            gtk_tree_store_set(a->cards, &it, CARD_PIX, rows[j].pix, CARD_TEXT, rows[j].text, CARD_DIR, rows[j].dir, -1);
            if (a->obs && !strcmp(rows[j].dir, a->obs->dir)) { sel = it; has_sel = 1; }
            if (j != i) { g_free(rows[j].key); rows[j].key = NULL; }
        }
        g_free(key);
        rows[i].key = NULL;
    }
    for (int i = 0; i < n; i++) {
        g_free(rows[i].dir);
        g_free(rows[i].text);
        if (rows[i].pix) g_object_unref(rows[i].pix);
    }
    g_free(rows);
    hg_strv_free(v, n);
    gtk_tree_view_expand_all(GTK_TREE_VIEW(a->cards_view));
    if (has_sel) {
        GtkTreeSelection *s = gtk_tree_view_get_selection(GTK_TREE_VIEW(a->cards_view));
        gtk_tree_selection_select_iter(s, &sel);
        GtkTreePath *p = gtk_tree_model_get_path(GTK_TREE_MODEL(a->cards), &sel);
        gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(a->cards_view), p, NULL, FALSE, 0, 0);
        gtk_tree_path_free(p);
    }
    a->filling = 0;
}

static void on_card_selected(GtkTreeSelection *s, App *a)
{
    if (a->filling) return;
    GtkTreeModel *m;
    GtkTreeIter it;
    if (!gtk_tree_selection_get_selected(s, &m, &it)) return;
    char *dir = NULL;
    gtk_tree_model_get(m, &it, CARD_DIR, &dir, -1);
    if (dir && (!a->obs || strcmp(dir, a->obs->dir))) app_open_obs(a, dir);
    g_free(dir);
}

static void on_group_by(GtkComboBox *c, App *a)
{
    a->group_by = gtk_combo_box_get_active(c);
    app_config_save(a);
    app_refresh_cards(a);
}

/* ---------- observación abierta ---------- */

void app_open_obs(App *a, const char *dir)
{
    char err[256];
    HgObs *o = hg_obs_load(dir, err, sizeof err);
    if (!o) { hg_message(a, GTK_MESSAGE_ERROR, _("No se pudo abrir la observación: %s"), err); return; }
    hg_obs_free(a->obs);
    a->obs = o;
    a->active_group = 0;
    a->selected_spot = 0;
    a->last_scale = 0;
    free_frame(a);
    a->cur = -1;
    refresh_frames(a);
    refresh_side(a);
    if (o->nframes > 0) set_frame(a, 0);
    else { a->view = VIEW_DISK; gtk_widget_queue_draw(a->area); }
    update_mode(a);
}

static void refresh_frames(App *a)
{
    a->filling = 1;
    gtk_list_store_clear(a->frames);
    for (int i = 0; a->obs && i < a->obs->nframes; i++) {
        const HgFrame *fr = &a->obs->frames[i];
        static const char *pl[] = { N_("<span foreground='#b00000'>sin ubicar</span>"), N_("limbo"), N_("por manchas"), N_("a mano") };
        char *name = g_markup_escape_text(base_name(fr->path), -1);
        char extra[96] = "";
        if (fr->placement == HG_PLACE_LIMB) snprintf(extra, sizeof extra, _(" · arco %.0f° · rms %.2f"), fr->span_deg, fr->rms);
        int n = 0;
        for (int j = 0; j < a->obs->nspots; j++) n += a->obs->spots[j].frame == i;
        char marks[96] = "";
        if (n) snprintf(marks, sizeof marks, _(" · %d marcas"), n);
        if (fr->stack_used > 0) {
            size_t l = strlen(marks);
            snprintf(marks + l, sizeof marks - l, _("\napilado: %d de %d cuadros · puntos de %d px%s"), fr->stack_used,
                     fr->stack_total, fr->stack_ap, fr->stack_enh[0] && a->show_enh ? _(" · realzado") : "");
        }
        char *t = g_strdup_printf("<b>%d</b>  %s\n<small>%s%s%s</small>", i + 1, name, _(pl[fr->placement & 3]), extra,
                                  marks);
        GdkPixbuf *pb = hg_frame_thumb_cached(a->obs->dir, fr->path, HG_FRAME_THUMB);
        GtkTreeIter it;
        gtk_list_store_append(a->frames, &it);
        gtk_list_store_set(a->frames, &it, FR_PIX, pb, FR_TEXT, t, FR_INDEX, i, -1);
        if (pb) g_object_unref(pb);
        g_free(t);
        g_free(name);
    }
    if (a->obs && a->cur >= 0 && a->cur < a->obs->nframes) {
        GtkTreePath *p = gtk_tree_path_new_from_indices(a->cur, -1);
        gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(a->frames_view)), p);
        gtk_tree_path_free(p);
    }
    a->filling = 0;
}

static void build_lut(App *a)
{
    const PmImage *im = shown(a);
    if (!im) return;
    static const PmPreset map[] = { PM_PRESET_PLANET, PM_PRESET_MOON, PM_PRESET_MINMAX, PM_PRESET_BRIGHT };
    PmDisplay d;
    pm_display_default(&d);
    double b, w;
    if (pm_preset_range(im, map[a->preset & 3], &b, &w) == 0 && w > b) { d.black = b; d.white = w; }
    pm_lut_build(&a->lut, &d, im);
}

static void set_frame(App *a, int idx)
{
    if (!a->obs || idx < 0 || idx >= a->obs->nframes) return;
    free_frame(a);
    a->cur = idx;
    HgFrameInfo info;
    char err[256];
    status(a, _("Leyendo %s…"), base_name(a->obs->frames[idx].path));
    pump();
    if (hg_frame_load(a->obs->frames[idx].path, &a->img, &info, err, sizeof err) != 0)
        status(a, _("No se pudo leer %s: %s"), a->obs->frames[idx].path, err);
    else
        status(a, _("Cuadro %d de %d: %s (%dx%d)"), idx + 1, a->obs->nframes, base_name(a->obs->frames[idx].path), info.w, info.h);
    const HgFrame *fr = &a->obs->frames[idx];
    if (a->img && a->show_enh && fr->stack_enh[0]) {
        HgFrameInfo ei;
        if (hg_frame_load(fr->stack_enh, &a->disp, &ei, err, sizeof err) != 0 || ei.w != a->img->w || ei.h != a->img->h) {
            if (a->disp) { pm_image_free(a->disp); a->disp = NULL; }
            status(a, _("No se pudo leer la versión realzada: se ve el apilado"));
        }
    }
    build_lut(a);
    a->fit = 1;
    a->view = VIEW_FRAME;
    refresh_frames(a);
    refresh_side(a);
    update_mode(a);
    gtk_widget_queue_draw(a->area);
}

static void on_frame_selected(GtkTreeSelection *s, App *a)
{
    if (a->filling) return;
    GtkTreeModel *m;
    GtkTreeIter it;
    if (!gtk_tree_selection_get_selected(s, &m, &it)) return;
    int idx;
    gtk_tree_model_get(m, &it, FR_INDEX, &idx, -1);
    if (idx != a->cur || a->view != VIEW_FRAME) set_frame(a, idx);
}

/* ---------- panel derecho ---------- */

static void refresh_side(App *a)
{
    HgObs *o = a->obs;
    a->filling = 1;
    gtk_list_store_clear(a->groups);
    if (!o) {
        gtk_label_set_markup(GTK_LABEL(a->title_label), _("<b>Sin observación</b> — N crea una nueva"));
        gtk_label_set_text(GTK_LABEL(a->totals_label), "");
        gtk_label_set_text(GTK_LABEL(a->seal_label), "");
        gtk_label_set_text(GTK_LABEL(a->limb_label), "");
        a->filling = 0;
        return;
    }
    char d[40];
    hg_fmt_iso(o->jd, d, sizeof d, ' ');
    HgSunEphem e;
    hg_sun_ephem(o->jd, &e);
    char *nm = g_markup_escape_text(o->instr.name, -1), *ob = g_markup_escape_text(o->observer, -1);
    char *t = g_strdup_printf(_("<b>%s UT</b> · %s · %s    <small>P %+.1f° · B0 %+.1f° · L0 %.0f° · rot. %d · %.1f″</small>"),
                              d, nm, ob, e.P, e.B0, e.L0, e.carrington, e.sd_arcsec);
    gtk_label_set_markup(GTK_LABEL(a->title_label), t);
    g_free(t); g_free(nm); g_free(ob);

    GtkTreeIter it, sel;
    int has = 0;
    for (int i = 0; i < o->ngroups; i++) {
        const HgGroup *g = &o->groups[i];
        int f = hg_group_count(o, g->id), np = 0;
        for (int j = 0; j < o->nspots; j++) np += o->spots[j].group == g->id && o->spots[j].type == HG_SPOT_PORE;
        char pores[32] = "";
        if (np) snprintf(pores, sizeof pores, ngettext(" (%d poro)", " (%d poros)", np), np);
        char *s = g_strdup_printf("<b>%d</b>   f %d%s%s%s", g->number, f, pores, g->zurich[0] ? "   " : "", g->zurich);
        gtk_list_store_append(a->groups, &it);
        gtk_list_store_set(a->groups, &it, GR_ID, g->id, GR_TEXT, s, -1);
        g_free(s);
        if (g->id == a->active_group) { sel = it; has = 1; }
    }
    if (has) gtk_tree_selection_select_iter(gtk_tree_view_get_selection(GTK_TREE_VIEW(a->groups_view)), &sel);

    int g, f;
    hg_obs_count(o, &g, &f);
    if (hg_band_photosphere(o->instr.band)) {
        t = g_strdup_printf("<span size='xx-large'><b>R %.1f</b></span>\ng %d · f %d · k %.3f%s", hg_obs_r(o), g, f,
                            hg_obs_k(o), o->instr.k_provisional && !o->sealed ? _(" (provisional)") : "");
    } else {
        t = g_strdup_printf(_("<b>g %d · f %d</b>\n<small>%s: banda cromosférica,\nno da número de Wolf</small>"), g, f,
                            hg_band_name(o->instr.band));
    }
    gtk_label_set_markup(GTK_LABEL(a->totals_label), t);
    g_free(t);

    if (o->sealed) {
        hg_fmt_iso(o->sealed_jd, d, sizeof d, ' ');
        char notes[48] = "";
        if (o->nnotes) snprintf(notes, sizeof notes, ngettext("\n%d nota agregada", "\n%d notas agregadas", o->nnotes), o->nnotes);
        t = g_strdup_printf(_("\xf0\x9f\x94\x92 Sellada el %s UT%s"), d, notes);
    } else t = g_strdup(_("Abierta — C la sella"));
    gtk_label_set_text(GTK_LABEL(a->seal_label), t);
    g_free(t);

    /* limbo del cuadro actual */
    double R = hg_obs_radius_px(o);
    if (a->cur >= 0 && a->cur < o->nframes) {
        const HgFrame *fr = &o->frames[a->cur];
        if (fr->placement == HG_PLACE_LIMB)
            t = g_strdup_printf(_("Centro (%.1f, %.1f)\nRadio %.1f px%s\nrms %.2f px · %d puntos · arco %.0f°"),
                                fr->cx + 1, fr->cy + 1, fr->r, fabs(fr->r - R) < 0.01 ? _(" (fijo)") : "", fr->rms,
                                fr->npoints, fr->span_deg);
        else if (fr->placement == HG_PLACE_MANUAL)
            t = g_strdup_printf(_("Ubicado a mano\ncentro (%.1f, %.1f), radio %.1f px"), fr->cx + 1, fr->cy + 1, fr->r);
        else t = g_strdup(_("Sin ubicar.\nL busca el limbo; si no se ve,\nubicalo a mano en la vista Disco (2)."));
    } else t = g_strdup("");
    char *full = R > 0 ? g_strdup_printf(_("%s\n<small>Radio esperado %.1f px (%.4f″/px)</small>"), t, R,
                                         hg_instrument_scale(&o->instr))
                       : g_strdup_printf(_("%s\n<small>Escala desconocida: radio libre</small>"), t);
    gtk_label_set_markup(GTK_LABEL(a->limb_label), full);
    g_free(full);
    g_free(t);
    gtk_widget_set_sensitive(a->fixed_check, R > 0);
    if (a->last_scale > 0) {
        t = g_strdup_printf(_("Usar %.4f″/px en el instrumento"), a->last_scale);
        gtk_button_set_label(GTK_BUTTON(a->calib_btn), t);
        g_free(t);
        gtk_widget_show(a->calib_btn);
    } else gtk_widget_hide(a->calib_btn);
    a->filling = 0;
}

static void on_group_selected(GtkTreeSelection *s, App *a)
{
    if (a->filling) return;
    GtkTreeModel *m;
    GtkTreeIter it;
    if (!gtk_tree_selection_get_selected(s, &m, &it)) return;
    gtk_tree_model_get(m, &it, GR_ID, &a->active_group, -1);
    update_mode(a);
    gtk_widget_queue_draw(a->area);
}

/* ---------- acciones ---------- */

static void act_limb(App *a, int all)
{
    if (!editable(a)) return;
    int fixed = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(a->fixed_check)) && hg_obs_radius_px(a->obs) > 0;
    int from = all ? 0 : a->cur, to = all ? a->obs->nframes : a->cur + 1, found = 0;
    if (from < 0) return;
    a->last_scale = 0;
    for (int i = from; i < to; i++) {
        PmImage *img = NULL;
        HgFrameInfo info;
        char err[256];
        HgLimbFit fit;
        if (i == a->cur && a->img) img = a->img;
        else {
            status(a, _("Limbo: cuadro %d de %d…"), i + 1, a->obs->nframes);
            pump();
            if (hg_frame_load(a->obs->frames[i].path, &img, &info, err, sizeof err) != 0) continue;
        }
        if (hg_place_by_limb(a->obs, i, img, fixed, &fit)) {
            found++;
            if (!fixed && fit.span_deg >= 90) {
                double jd = a->obs->frames[i].jd > 0 ? a->obs->frames[i].jd : a->obs->jd;
                HgSunEphem e;
                hg_sun_ephem(jd, &e);
                a->last_scale = e.sd_arcsec / fit.r;
            }
            if (!all) status(a, _("Limbo encontrado: radio %.1f px, rms %.2f px, arco %.0f°%s%s"), fit.r, fit.rms,
                             fit.span_deg, fit.msg[0] ? " — " : "", fit.msg);
        } else if (!all) status(a, _("Cuadro %d: %s"), i + 1, fit.msg);
        if (img != a->img) pm_image_free(img);
    }
    if (all) status(a, _("Limbo encontrado en %d de %d cuadros"), found, to - from);
    refresh_frames(a);
    app_changed(a);
}

static void act_calibrate(App *a)
{
    if (!a->obs || !(a->last_scale > 0)) return;
    HgInstrument *in = hg_instruments_find(&a->instr, a->obs->instrument);
    if (!hg_confirm(a, _("¿Guardar la escala %.4f″/px en «%s»?\n\nSe usa para el radio fijo de las próximas búsquedas "
                       "del limbo con este instrumento."), a->last_scale, a->obs->instr.name))
        return;
    if (in) in->scale = a->last_scale;
    a->obs->instr.scale = a->last_scale;
    a->last_scale = 0;
    hg_instruments_store(a);
    app_changed(a);
}

static void act_import(App *a)
{
    if (!a->obs) { if (!hg_new_obs_dialog(a)) return; }
    if (!editable(a)) { hg_message(a, GTK_MESSAGE_INFO, _("La observación está sellada: no se agregan cuadros.")); return; }
    GtkWidget *d = gtk_file_chooser_dialog_new(_("Importar imágenes de la sesión"), GTK_WINDOW(a->win),
                                               GTK_FILE_CHOOSER_ACTION_OPEN, GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL,
                                               GTK_STOCK_OPEN, GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(d), TRUE);
    GtkFileFilter *f = gtk_file_filter_new();
    gtk_file_filter_set_name(f, _("Imágenes (FITS, PNG, JPG, TIFF, BMP)"));
    const char *pats[] = { "*.fit", "*.fits", "*.fts", "*.FIT", "*.FITS", "*.png", "*.PNG", "*.jpg", "*.jpeg",
                           "*.JPG", "*.tif", "*.tiff", "*.TIF", "*.bmp", "*.BMP" };
    for (size_t i = 0; i < sizeof pats / sizeof *pats; i++) gtk_file_filter_add_pattern(f, pats[i]);
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(d), f);
    f = gtk_file_filter_new();
    gtk_file_filter_set_name(f, _("Todos los archivos"));
    gtk_file_filter_add_pattern(f, "*");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(d), f);
    GSList *files = NULL;
    if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT) files = gtk_file_chooser_get_filenames(GTK_FILE_CHOOSER(d));
    gtk_widget_destroy(d);
    if (!files) return;
    GString *bad = g_string_new("");
    int first = -1, n = 0, total = (int)g_slist_length(files), limb = 0, ok = 0;
    int fixed = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(a->fixed_check));
    for (GSList *l = files; l; l = l->next, n++) {
        char err[256];
        HgLimbFit fit;
        status(a, _("Importando %d de %d: %s…"), n + 1, total, base_name(l->data));
        pump();
        int idx = hg_import_file(a->obs, l->data, fixed, &fit, err, sizeof err);
        if (idx < 0) g_string_append_printf(bad, "%s: %s\n", base_name(l->data), err);
        else { if (first < 0) first = idx; limb += fit.ok; ok++; }
        g_free(l->data);
    }
    g_slist_free(files);
    status(a, _("Importados %d de %d cuadros, %d con el limbo ubicado"), ok, total, limb);
    if (bad->len) hg_message(a, GTK_MESSAGE_WARNING, _("Algunas imágenes no se agregaron:\n\n%s\nUna observación usa un "
                             "solo instrumento: otro instrumento es otra observación."), bad->str);
    g_string_free(bad, TRUE);
    app_changed(a);
    refresh_frames(a);
    app_refresh_cards(a);
    gtk_notebook_set_current_page(GTK_NOTEBOOK(a->notebook), 1);
    if (first >= 0) set_frame(a, first);
}

static void act_video(App *a)
{
    if (!a->obs) { if (!hg_new_obs_dialog(a)) return; }
    if (!editable(a)) { hg_message(a, GTK_MESSAGE_INFO, _("La observación está sellada: no se agregan cuadros.")); return; }
    GtkWidget *d = gtk_file_chooser_dialog_new(_("Apilar un video"), GTK_WINDOW(a->win), GTK_FILE_CHOOSER_ACTION_OPEN,
                                               GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL, GTK_STOCK_OPEN, GTK_RESPONSE_ACCEPT,
                                               NULL);
    GtkFileFilter *f = gtk_file_filter_new();
    gtk_file_filter_set_name(f, _("Videos y secuencias (SER, AVI; o una imagen de la secuencia)"));
    const char *pats[] = { "*.ser", "*.SER", "*.avi", "*.AVI", "*.bmp", "*.BMP", "*.fit", "*.fits", "*.FIT", "*.png",
                           "*.PNG", "*.tif", "*.tiff", "*.TIF", "*.txt" };
    for (size_t i = 0; i < sizeof pats / sizeof *pats; i++) gtk_file_filter_add_pattern(f, pats[i]);
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(d), f);
    f = gtk_file_filter_new();
    gtk_file_filter_set_name(f, _("Todos los archivos"));
    gtk_file_filter_add_pattern(f, "*");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(d), f);
    char *video = NULL;
    if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT) video = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(d));
    gtk_widget_destroy(d);
    if (!video) return;
    HgStackOpts o;
    hg_stack_opts_default(&o);
    if (a->stack_keep > 0) o.keep_pct = a->stack_keep;
    if (a->stack_ap > 0) o.ap_arcsec = a->stack_ap;
    double scale = hg_instrument_scale(&a->obs->instr);
    if (!hg_stack_dialog(a, video, scale, &o)) { g_free(video); return; }
    a->stack_keep = o.keep_pct;
    a->stack_ap = o.ap_arcsec;
    int fixed = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(a->fixed_check));
    HgBusy *b = hg_busy_new(a, _("Apilando el video…"));
    HgLimbFit fit;
    HgStackInfo si;
    char err[256];
    gint64 t0 = g_get_monotonic_time();
    int idx = hg_import_video(a->obs, video, &o, fixed, &fit, &si, hg_busy_progress, b, err, sizeof err);
    int cancelled = hg_busy_cancelled(b);
    hg_busy_free(b);
    if (idx < 0) {
        if (cancelled) status(a, _("Apilado cancelado"));
        else hg_message(a, GTK_MESSAGE_WARNING, _("No se pudo apilar %s:\n\n%s"), base_name(video), err);
        g_free(video);
        return;
    }
    status(a, _("Apilado en %.0f s: %d de %d cuadros, puntos de %d px, %.1f bits útiles%s"),
           (g_get_monotonic_time() - t0) / 1e6, si.used, si.total, si.ap_px, si.bits,
           fit.ok ? _(" · limbo ubicado") : _(" · sin limbo: ubicalo a mano en la vista Disco"));
    g_free(video);
    if (o.enhance) a->show_enh = 1;
    app_changed(a);
    refresh_frames(a);
    app_refresh_cards(a);
    gtk_notebook_set_current_page(GTK_NOTEBOOK(a->notebook), 1);
    set_frame(a, idx);
}

static void act_toggle_enh(App *a)
{
    a->show_enh = !a->show_enh;
    if (a->cur >= 0 && a->obs && a->cur < a->obs->nframes) {
        if (!a->obs->frames[a->cur].stack_enh[0]) {
            status(a, a->show_enh ? _("Apilados realzados: este cuadro no tiene versión realzada")
                                  : _("Apilados sin realzar"));
            refresh_frames(a);
            return;
        }
        set_frame(a, a->cur);
        status(a, a->show_enh ? _("Se ve el apilado realzado (el limbo y el conteo usan el apilado sin realzar)")
                              : _("Se ve el apilado sin realzar"));
    }
}

static void act_remove_frame(App *a)
{
    if (!editable(a) || a->cur < 0) return;
    if (!hg_confirm(a, _("¿Quitar el cuadro %d (%s) de la observación?\n\nEl archivo no se borra. Las marcas hechas en él "
                       "quedan en el disco."), a->cur + 1, base_name(a->obs->frames[a->cur].path)))
        return;
    hg_obs_remove_frame(a->obs, a->cur);
    free_frame(a);
    int next = a->cur < a->obs->nframes ? a->cur : a->obs->nframes - 1;
    a->cur = -1;
    app_changed(a);
    refresh_frames(a);
    if (next >= 0) set_frame(a, next);
}

static void act_seal(App *a)
{
    if (!a->obs || a->obs->sealed) return;
    int g, f;
    hg_obs_count(a->obs, &g, &f);
    if (!hg_confirm(a, _("¿Sellar la observación?\n\ng %d · f %d · R %.1f\n\nDespués del sello la observación queda "
                       "cerrada: no se cambian cuadros, manchas ni grupos. Se pueden agregar notas."), g, f, hg_obs_r(a->obs)))
        return;
    hg_obs_seal(a->obs);
    a->mark = 0;
    app_changed(a);
    app_refresh_cards(a);
    update_mode(a);
}

static void merge_into(GtkMenuItem *mi, App *a)
{
    int into = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(mi), "group"));
    hg_obs_merge_groups(a->obs, a->active_group, into);
    a->active_group = into;
    app_changed(a);
}

static void act_merge(App *a)
{
    if (!editable(a) || a->active_group <= 0 || a->obs->ngroups < 2) {
        status(a, _("Elegí un grupo en la lista para unirlo con otro"));
        return;
    }
    GtkWidget *m = gtk_menu_new();
    HgGroup *act = hg_obs_group(a->obs, a->active_group);
    for (int i = 0; i < a->obs->ngroups; i++) {
        HgGroup *g = &a->obs->groups[i];
        if (g->id == a->active_group) continue;
        char t[64];
        snprintf(t, sizeof t, _("Unir el %d con el grupo %d"), act ? act->number : 0, g->number);
        GtkWidget *it = gtk_menu_item_new_with_label(t);
        g_object_set_data(G_OBJECT(it), "group", GINT_TO_POINTER(g->id));
        g_signal_connect(it, "activate", G_CALLBACK(merge_into), a);
        gtk_menu_shell_append(GTK_MENU_SHELL(m), it);
    }
    gtk_widget_show_all(m);
    gtk_menu_popup(GTK_MENU(m), NULL, NULL, NULL, NULL, 0, gtk_get_current_event_time());
}

static void act_delete_spot(App *a)
{
    if (!editable(a) || a->selected_spot <= 0) return;
    hg_obs_remove_spot(a->obs, a->selected_spot);
    a->selected_spot = 0;
    app_changed(a);
}

static void act_new_group(App *a)
{
    if (!editable(a)) return;
    a->active_group = -1;
    a->mark = 1;
    if (a->view != VIEW_FRAME && a->cur >= 0) set_frame(a, a->cur);
    gtk_tree_selection_unselect_all(gtk_tree_view_get_selection(GTK_TREE_VIEW(a->groups_view)));
    update_mode(a);
}

static void act_renumber(App *a)
{
    if (!editable(a)) return;
    hg_obs_tidy_groups(a->obs);
    app_changed(a);
}

/* ---------- vista ---------- */

static PmView frame_view(App *a, int W, int H)
{
    PmView v = { 0 };
    v.flip_y = 1;
    if (a->fit && a->img) {
        a->zoom = fmin((double)W / a->img->w, (double)H / a->img->h);
        a->x0 = -(W / a->zoom - a->img->w) / 2;
        a->y0 = -(H / a->zoom - a->img->h) / 2;
    }
    v.zoom = a->zoom > 0 ? a->zoom : 1;
    v.x0 = a->x0;
    v.y0 = a->y0;
    return v;
}

/* píxel de memoria (centro en enteros) ↔ pantalla */
static void mem_to_screen(App *a, const PmView *v, double x, double y, double *sx, double *sy)
{
    pm_image_to_view(a->img, v, x + 0.5, y + 0.5, sx, sy);
}

static void screen_to_mem(App *a, const PmView *v, double sx, double sy, double *x, double *y)
{
    pm_view_to_image(a->img, v, sx, sy, x, y);
    *x -= 0.5;
    *y -= 0.5;
}

static double group_rgb(const HgObs *o, int gid, int k)
{
    static const double P[][3] = { { 0.95, 0.25, 0.15 }, { 0.25, 0.55, 1.0 }, { 0.25, 0.85, 0.30 }, { 0.85, 0.40, 0.95 },
                                   { 1.0, 0.65, 0.10 }, { 0.15, 0.85, 0.85 }, { 0.85, 0.60, 0.35 }, { 1.0, 0.40, 0.70 } };
    const HgGroup *g = NULL;
    for (int i = 0; i < o->ngroups; i++) if (o->groups[i].id == gid) g = &o->groups[i];
    int n = g ? (g->number - 1) % 8 : 0;
    return P[n < 0 ? 0 : n][k];
}

static void draw_frame(App *a, cairo_t *cr, int W, int H)
{
    cairo_set_source_rgb(cr, 0.12, 0.12, 0.13);
    cairo_paint(cr);
    if (!a->img) {
        cairo_set_source_rgb(cr, 0.7, 0.7, 0.7);
        cairo_move_to(cr, 20, 30);
        cairo_show_text(cr, a->obs ? (a->obs->nframes ? _("No se pudo leer el cuadro") : _("Sin cuadros: I importa las imágenes de la sesión"))
                                   : _("N crea una observación nueva"));
        return;
    }
    PmView v = frame_view(a, W, H);
    GdkPixbuf *pb = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, W, H);
    pm_render_rgb(shown(a), &a->lut, &v, gdk_pixbuf_get_pixels(pb), W, H, gdk_pixbuf_get_rowstride(pb), 0x1e1e21);
    gdk_cairo_set_source_pixbuf(cr, pb, 0, 0);
    cairo_paint(cr);
    g_object_unref(pb);

    const HgFrame *fr = &a->obs->frames[a->cur];
    if (fr->r > 0 && fr->placement != HG_PLACE_NONE) {
        double sx, sy;
        mem_to_screen(a, &v, fr->cx, fr->cy, &sx, &sy);
        double rr = fr->r * v.zoom;
        double d[] = { 6, 4 };
        cairo_set_line_width(cr, 1);
        cairo_set_dash(cr, d, 2, 0);
        cairo_set_source_rgba(cr, 0.2, 0.9, 1.0, 0.8);
        cairo_arc(cr, sx, sy, rr, 0, 2 * M_PI);
        cairo_stroke(cr);
        cairo_set_dash(cr, NULL, 0, 0);
        /* centro, si cae cerca */
        if (sx > -50 && sx < W + 50 && sy > -50 && sy < H + 50) {
            cairo_move_to(cr, sx - 6, sy); cairo_line_to(cr, sx + 6, sy);
            cairo_move_to(cr, sx, sy - 6); cairo_line_to(cr, sx, sy + 6);
            cairo_stroke(cr);
        }
        /* manchas (de todos los cuadros) proyectadas en este */
        const HgObs *o = a->obs;
        double ring = fmax(7, 14 * v.zoom);
        for (int i = 0; i < o->nspots; i++) {
            const HgSpot *s = &o->spots[i];
            double x, y;
            hg_disk_to_frame(o, a->cur, s->u, s->v, &x, &y);
            mem_to_screen(a, &v, x, y, &sx, &sy);
            if (sx < -20 || sx > W + 20 || sy < -20 || sy > H + 20) continue;
            cairo_set_source_rgb(cr, group_rgb(o, s->group, 0), group_rgb(o, s->group, 1), group_rgb(o, s->group, 2));
            cairo_set_line_width(cr, s->id == a->selected_spot ? 3 : (s->group == a->active_group ? 2 : 1.3));
            double r = s->type == HG_SPOT_PORE ? ring * 0.6 : s->type == HG_SPOT_PENUMBRA ? ring * 1.6 : ring;
            if (s->type == HG_SPOT_PENUMBRA) { double dd[] = { 3, 3 }; cairo_set_dash(cr, dd, 2, 0); }
            cairo_arc(cr, sx, sy, r, 0, 2 * M_PI);
            cairo_stroke(cr);
            cairo_set_dash(cr, NULL, 0, 0);
            if (s->frame != a->cur) {   /* marcada desde otro cuadro */
                cairo_arc(cr, sx, sy, 1.5, 0, 2 * M_PI);
                cairo_fill(cr);
            }
        }
        /* número de cada grupo */
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
        cairo_set_font_size(cr, 13);
        for (int g = 0; g < o->ngroups; g++) {
            double best = -1e9, bx = 0, by = 0;
            for (int i = 0; i < o->nspots; i++) {
                if (o->spots[i].group != o->groups[g].id) continue;
                double x, y;
                hg_disk_to_frame(o, a->cur, o->spots[i].u, o->spots[i].v, &x, &y);
                mem_to_screen(a, &v, x, y, &sx, &sy);
                if (-sy > best) { best = -sy; bx = sx; by = sy; }
            }
            if (best == -1e9 || bx < 0 || bx > W || by < 0 || by > H) continue;
            char t[12];
            snprintf(t, sizeof t, "%d", o->groups[g].number);
            cairo_set_source_rgb(cr, group_rgb(o, o->groups[g].id, 0), group_rgb(o, o->groups[g].id, 1),
                                 group_rgb(o, o->groups[g].id, 2));
            cairo_move_to(cr, bx + ring + 3, by - ring - 3);
            cairo_show_text(cr, t);
        }
    } else {
        cairo_set_source_rgb(cr, 1, 0.4, 0.35);
        cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
        cairo_set_font_size(cr, 13);
        cairo_move_to(cr, 16, 24);
        cairo_show_text(cr, _("Cuadro sin ubicar: L busca el limbo; si no se ve, ubicalo a mano en la vista Disco (2)"));
    }
}

static void disk_geom(App *a, int W, int H, double *x0, double *y0, double *rad)
{
    (void)a;
    *x0 = W / 2.0;
    *y0 = H / 2.0;
    *rad = 0.43 * (W < H ? W : H);
}

static void draw_disk_view(App *a, cairo_t *cr, int W, int H)
{
    cairo_set_source_rgb(cr, 0.80, 0.79, 0.76);
    cairo_paint(cr);
    if (!a->obs) return;
    double x0, y0, rad;
    disk_geom(a, W, H, &x0, &y0, &rad);
    HgDiskStyle st = { 1, a->cur, a->active_group, a->selected_spot, 1, 0 };
    hg_draw_disk(cr, x0, y0, rad, a->obs, &st);
    cairo_set_source_rgb(cr, 0.25, 0.25, 0.25);
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 11);
    cairo_move_to(cr, 10, H - 10);
    cairo_show_text(cr, _("Orientación de la imagen (x a la derecha, y arriba). Las coordenadas heliográficas llegan en la 0.3."));
}

static gboolean on_expose(GtkWidget *w, GdkEventExpose *ev, App *a)
{
    (void)ev;
    GtkAllocation al;
    gtk_widget_get_allocation(w, &al);
    cairo_t *cr = gdk_cairo_create(gtk_widget_get_window(w));
    if (a->view == VIEW_FRAME) draw_frame(a, cr, al.width, al.height);
    else draw_disk_view(a, cr, al.width, al.height);
    cairo_destroy(cr);
    return TRUE;
}

static int frame_placed(App *a)
{
    return a->obs && a->cur >= 0 && a->obs->frames[a->cur].placement != HG_PLACE_NONE && a->obs->frames[a->cur].r > 0;
}

static gboolean on_button(GtkWidget *w, GdkEventButton *ev, App *a)
{
    gtk_widget_grab_focus(w);
    if (!a->obs) return TRUE;
    GtkAllocation al;
    gtk_widget_get_allocation(w, &al);
    if (ev->type == GDK_BUTTON_RELEASE) {
        if (a->moving_frame) {
            a->moving_frame = FALSE;
            a->obs->frames[a->cur].placement = HG_PLACE_MANUAL;
            refresh_frames(a);
            app_changed(a);
        }
        a->dragging = FALSE;
        return TRUE;
    }
    if (ev->type != GDK_BUTTON_PRESS) return TRUE;
    a->drag_x = ev->x;
    a->drag_y = ev->y;

    if (a->view == VIEW_DISK) {
        double x0, y0, rad;
        disk_geom(a, al.width, al.height, &x0, &y0, &rad);
        double u = (ev->x - x0) / rad, v = -(ev->y - y0) / rad;
        int id = hg_obs_spot_near(a->obs, u, v, 8 / rad);
        if (id > 0) {
            a->selected_spot = id;
            a->active_group = hg_obs_spot(a->obs, id)->group;
            refresh_side(a);
            gtk_widget_queue_draw(w);
            return TRUE;
        }
        /* arrastrar el cuadro actual si no está ubicado por limbo */
        if (editable(a) && a->cur >= 0 && ev->button == 1) {
            HgFrame *fr = &a->obs->frames[a->cur];
            if (fr->placement == HG_PLACE_LIMB) { status(a, _("El cuadro %d está ubicado por el limbo"), a->cur + 1); return TRUE; }
            if (!(fr->r > 0)) fr->r = hg_ref_radius(a->obs);
            if (!(fr->r > 0)) { status(a, _("Sin escala ni limbo en otro cuadro: no se sabe el radio del disco")); return TRUE; }
            a->moving_frame = TRUE;
        }
        return TRUE;
    }

    if (!a->img) return TRUE;
    PmView v = frame_view(a, al.width, al.height);
    double x, y, u, vv;
    screen_to_mem(a, &v, ev->x, ev->y, &x, &y);
    int placed = frame_placed(a) && hg_frame_to_disk(a->obs, a->cur, x, y, &u, &vv);
    double tol = placed ? fmax(8 / v.zoom, 3.0 / fmax(1e-6, hg_instrument_scale(&a->obs->instr))) / a->obs->frames[a->cur].r : 0;
    if (placed && hg_instrument_scale(&a->obs->instr) <= 0) tol = 8 / v.zoom / a->obs->frames[a->cur].r;
    int near = placed ? hg_obs_spot_near(a->obs, u, vv, tol) : -1;

    if (a->mark && ev->button == 3) {
        if (near > 0 && editable(a)) { hg_obs_remove_spot(a->obs, near); a->selected_spot = 0; app_changed(a); }
        return TRUE;
    }
    if (a->mark && ev->button == 1 && editable(a)) {
        if (!placed) { status(a, _("Primero ubicá el cuadro: L busca el limbo")); return TRUE; }
        if (near > 0) {
            HgSpot *s = hg_obs_spot(a->obs, near);
            a->selected_spot = near;
            a->active_group = s->group;
            if (s->frame != a->cur && s->frame >= 0) status(a, _("Esa mancha ya está marcada desde el cuadro %d"), s->frame + 1);
            refresh_side(a);
            gtk_widget_queue_draw(w);
            return TRUE;
        }
        HgSpotType t = (ev->state & GDK_SHIFT_MASK) ? HG_SPOT_PORE : HG_SPOT_UMBRA;
        int id = hg_obs_add_spot(a->obs, a->cur, u, vv, t, a->active_group);
        if (id > 0) {
            a->selected_spot = id;
            a->active_group = hg_obs_spot(a->obs, id)->group;
            update_mode(a);
            refresh_frames(a);
            app_changed(a);
        }
        return TRUE;
    }
    if (near > 0) {
        a->selected_spot = near;
        a->active_group = hg_obs_spot(a->obs, near)->group;
        refresh_side(a);
        gtk_widget_queue_draw(w);
        return TRUE;
    }
    if (ev->button == 1 || ev->button == 2) a->dragging = TRUE;
    return TRUE;
}

static gboolean on_motion(GtkWidget *w, GdkEventMotion *ev, App *a)
{
    if (!a->obs) return TRUE;
    GtkAllocation al;
    gtk_widget_get_allocation(w, &al);
    double dx = ev->x - a->drag_x, dy = ev->y - a->drag_y;
    if (a->view == VIEW_DISK) {
        double x0, y0, rad;
        disk_geom(a, al.width, al.height, &x0, &y0, &rad);
        if (a->moving_frame) {
            HgFrame *fr = &a->obs->frames[a->cur];
            double du = dx / rad, dv = -dy / rad;
            fr->cx -= du * fr->r;
            fr->cy -= dv * fr->r;
            for (int i = 0; i < a->obs->nspots; i++)
                if (a->obs->spots[i].frame == a->cur) { a->obs->spots[i].u += du; a->obs->spots[i].v += dv; }
            a->drag_x = ev->x;
            a->drag_y = ev->y;
            gtk_widget_queue_draw(w);
        }
        double u = (ev->x - x0) / rad, v = -(ev->y - y0) / rad, rho = hypot(u, v);
        if (rho <= 1) status(a, "u %+.3f  v %+.3f   ρ %.3f   μ %.3f", u, v, rho, sqrt(1 - rho * rho));
        else status(a, _("fuera del disco (ρ %.3f)"), rho);
        return TRUE;
    }
    if (!a->img) return TRUE;
    if (a->dragging) {
        a->fit = 0;
        a->x0 -= dx / a->zoom;
        a->y0 -= dy / a->zoom;
        a->drag_x = ev->x;
        a->drag_y = ev->y;
        gtk_widget_queue_draw(w);
    }
    PmView v = frame_view(a, al.width, al.height);
    double x, y, u, vv;
    screen_to_mem(a, &v, ev->x, ev->y, &x, &y);
    int ix = (int)floor(x + 0.5), iy = (int)floor(y + 0.5);
    float val = pm_image_get(a->img, 0, ix, iy);
    char s[256];
    int n = snprintf(s, sizeof s, _("x %d  y %d   valor %.0f"), ix + 1, iy + 1, val);
    if (frame_placed(a) && hg_frame_to_disk(a->obs, a->cur, x, y, &u, &vv) && n > 0) {
        double rho = hypot(u, vv);
        snprintf(s + n, sizeof s - (size_t)n, rho <= 1 ? "    u %+.3f  v %+.3f   ρ %.3f   μ %.3f" : _("    fuera del disco"),
                 u, vv, rho, rho <= 1 ? sqrt(1 - rho * rho) : 0);
    }
    gtk_label_set_text(GTK_LABEL(a->info_label), s);
    return TRUE;
}

static void zoom_at(App *a, double f, double sx, double sy)
{
    if (!a->img || a->view != VIEW_FRAME) return;
    GtkAllocation al;
    gtk_widget_get_allocation(a->area, &al);
    frame_view(a, al.width, al.height);
    a->fit = 0;
    double nz = fmin(16, fmax(0.02, a->zoom * f));
    a->x0 += sx / a->zoom - sx / nz;
    a->y0 += sy / a->zoom - sy / nz;
    a->zoom = nz;
    gtk_widget_queue_draw(a->area);
}

static gboolean on_scroll(GtkWidget *w, GdkEventScroll *ev, App *a)
{
    (void)w;
    if (ev->direction == GDK_SCROLL_UP) zoom_at(a, 1.25, ev->x, ev->y);
    else if (ev->direction == GDK_SCROLL_DOWN) zoom_at(a, 0.8, ev->x, ev->y);
    return TRUE;
}

/* ---------- teclado ---------- */

static void set_view(App *a, int v)
{
    if (v == VIEW_FRAME && a->cur >= 0 && !a->img) { set_frame(a, a->cur); return; }
    a->view = v;
    update_mode(a);
    gtk_widget_queue_draw(a->area);
}

static gboolean on_key(GtkWidget *w, GdkEventKey *ev, App *a)
{
    (void)w;
    GtkWidget *focus = gtk_window_get_focus(GTK_WINDOW(a->win));
    if (focus && (GTK_IS_ENTRY(focus) || GTK_IS_TEXT_VIEW(focus))) return FALSE;
    guint k = ev->keyval;
    int ctrl = ev->state & GDK_CONTROL_MASK;
    if (ctrl) {
        if (k == GDK_q || k == GDK_Q) { gtk_main_quit(); return TRUE; }
        return FALSE;
    }
    switch (k) {
    case GDK_F1: hg_keys_dialog(a); return TRUE;
    case GDK_F11: {
        GdkWindowState s = gdk_window_get_state(gtk_widget_get_window(a->win));
        if (s & GDK_WINDOW_STATE_FULLSCREEN) gtk_window_unfullscreen(GTK_WINDOW(a->win));
        else gtk_window_fullscreen(GTK_WINDOW(a->win));
        return TRUE; }
    case GDK_n: case GDK_N: hg_new_obs_dialog(a); return TRUE;
    case GDK_i: case GDK_I: act_import(a); return TRUE;
    case GDK_v: case GDK_V: act_video(a); return TRUE;
    case GDK_w: case GDK_W: act_toggle_enh(a); return TRUE;
    case GDK_l: act_limb(a, 0); return TRUE;
    case GDK_L: act_limb(a, 1); return TRUE;
    case GDK_1: set_view(a, VIEW_FRAME); return TRUE;
    case GDK_2: set_view(a, VIEW_DISK); return TRUE;
    case GDK_m: case GDK_M:
        if (!editable(a)) return TRUE;
        a->mark = !a->mark;
        if (a->mark && a->view != VIEW_FRAME) set_view(a, VIEW_FRAME);
        update_mode(a);
        return TRUE;
    case GDK_g: case GDK_G: act_new_group(a); return TRUE;
    case GDK_u: case GDK_U: act_merge(a); return TRUE;
    case GDK_r: case GDK_R: act_renumber(a); return TRUE;
    case GDK_x: case GDK_X: case GDK_Delete: act_delete_spot(a); return TRUE;
    case GDK_c: case GDK_C: act_seal(a); return TRUE;
    case GDK_a: case GDK_A: hg_note_dialog(a); return TRUE;
    case GDK_Tab: case GDK_ISO_Left_Tab:
        if (a->obs && a->obs->nframes) {
            int n = a->obs->nframes, d = (k == GDK_ISO_Left_Tab || (ev->state & GDK_SHIFT_MASK)) ? -1 : 1;
            set_frame(a, ((a->cur < 0 ? 0 : a->cur) + d + n) % n);
        }
        return TRUE;
    case GDK_plus: case GDK_KP_Add: case GDK_equal: {
        GtkAllocation al; gtk_widget_get_allocation(a->area, &al);
        zoom_at(a, 1.25, al.width / 2.0, al.height / 2.0); return TRUE; }
    case GDK_minus: case GDK_KP_Subtract: {
        GtkAllocation al; gtk_widget_get_allocation(a->area, &al);
        zoom_at(a, 0.8, al.width / 2.0, al.height / 2.0); return TRUE; }
    case GDK_0: a->fit = 1; gtk_widget_queue_draw(a->area); return TRUE;
    case GDK_Escape: a->mark = 0; a->selected_spot = 0; update_mode(a); gtk_widget_queue_draw(a->area); return TRUE;
    }
    return FALSE;
}

/* ---------- construcción de la ventana ---------- */

static void on_preset(GtkComboBox *c, App *a)
{
    a->preset = gtk_combo_box_get_active(c);
    build_lut(a);
    gtk_widget_queue_draw(a->area);
}

#define CB(name, expr) static void cb_##name(GtkWidget *w, App *a) { (void)w; (void)a; expr; }
CB(new_obs, hg_new_obs_dialog(a))
CB(import, act_import(a))
CB(video, act_video(a))
CB(toggle_enh, act_toggle_enh(a))
CB(remove_frame, act_remove_frame(a))
CB(limb, act_limb(a, 0))
CB(limb_all, act_limb(a, 1))
CB(calibrate, act_calibrate(a))
CB(new_group, act_new_group(a))
CB(merge, act_merge(a))
CB(renumber, act_renumber(a))
CB(delete_spot, act_delete_spot(a))
CB(seal, act_seal(a))
CB(note, hg_note_dialog(a))
CB(instruments, hg_instruments_dialog(a))
CB(keys, hg_keys_dialog(a))
CB(help, hg_help_dialog(a))
CB(about, hg_about_dialog(a))
CB(view_frame, set_view(a, VIEW_FRAME))
CB(view_disk, set_view(a, VIEW_DISK))
CB(quit, gtk_main_quit())

static void cb_language(GtkWidget *w, App *a) { (void)w; i18n_dialog(GTK_WINDOW(a->win)); }

static void cb_theme(GtkCheckMenuItem *mi, App *a)
{
    a->classic_theme = gtk_check_menu_item_get_active(mi);
    app_config_save(a);
    status(a, _("El tema se aplica la próxima vez que se abra Heliographia"));
}

static GtkWidget *menu_item(GtkWidget *menu, const char *label, const char *key, GCallback cb, App *a)
{
    GtkWidget *it;
    if (key) {
        it = gtk_menu_item_new();
        GtkWidget *hb = gtk_hbox_new(FALSE, 16);
        GtkWidget *l = gtk_label_new_with_mnemonic(label);
        gtk_label_set_mnemonic_widget(GTK_LABEL(l), it);
        gtk_misc_set_alignment(GTK_MISC(l), 0, 0.5);
        gtk_box_pack_start(GTK_BOX(hb), l, TRUE, TRUE, 0);
        GtkWidget *kl = gtk_label_new(key);
        gtk_widget_set_sensitive(kl, FALSE);
        gtk_box_pack_end(GTK_BOX(hb), kl, FALSE, FALSE, 0);
        gtk_container_add(GTK_CONTAINER(it), hb);
    } else it = gtk_menu_item_new_with_mnemonic(label);
    g_signal_connect(it, "activate", cb, a);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), it);
    return it;
}

static GtkWidget *submenu(GtkWidget *bar, const char *label)
{
    GtkWidget *m = gtk_menu_new(), *it = gtk_menu_item_new_with_mnemonic(label);
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(it), m);
    gtk_menu_shell_append(GTK_MENU_SHELL(bar), it);
    return m;
}

static GtkWidget *frame_box(const char *title, GtkWidget *child)
{
    GtkWidget *f = gtk_frame_new(title);
    gtk_container_set_border_width(GTK_CONTAINER(child), 4);
    gtk_container_add(GTK_CONTAINER(f), child);
    return f;
}

static GtkWidget *button(const char *label, GCallback cb, App *a)
{
    GtkWidget *b = gtk_button_new_with_label(label);
    gtk_widget_set_can_focus(b, FALSE);
    g_signal_connect(b, "clicked", cb, a);
    return b;
}

static GtkWidget *scrolled(GtkWidget *child)
{
    GtkWidget *s = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(s), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(s), GTK_SHADOW_IN);
    gtk_container_add(GTK_CONTAINER(s), child);
    return s;
}

static GtkWidget *pix_text_view(GtkTreeModel *m, int pixcol, int textcol)
{
    GtkWidget *tv = gtk_tree_view_new_with_model(m);
    gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(tv), FALSE);
    gtk_tree_view_set_enable_search(GTK_TREE_VIEW(tv), FALSE);
    GtkTreeViewColumn *c = gtk_tree_view_column_new();
    if (pixcol >= 0) {
        GtkCellRenderer *r = gtk_cell_renderer_pixbuf_new();
        gtk_cell_renderer_set_padding(r, 3, 3);
        gtk_tree_view_column_pack_start(c, r, FALSE);
        gtk_tree_view_column_add_attribute(c, r, "pixbuf", pixcol);
    }
    GtkCellRenderer *t = gtk_cell_renderer_text_new();
    gtk_tree_view_column_pack_start(c, t, TRUE);
    gtk_tree_view_column_add_attribute(c, t, "markup", textcol);
    gtk_tree_view_append_column(GTK_TREE_VIEW(tv), c);
    return tv;
}

/* ---------- barra de herramientas (criterio común de la familia: sculptor_icons) ---------- */

static void cb_zoom_in(GtkWidget *w, App *a)
{
    (void)w;
    GtkAllocation al;
    gtk_widget_get_allocation(a->area, &al);
    zoom_at(a, 1.25, al.width / 2.0, al.height / 2.0);
}

static void cb_zoom_out(GtkWidget *w, App *a)
{
    (void)w;
    GtkAllocation al;
    gtk_widget_get_allocation(a->area, &al);
    zoom_at(a, 0.8, al.width / 2.0, al.height / 2.0);
}

static void cb_zoom_fit(GtkWidget *w, App *a) { (void)w; a->fit = 1; gtk_widget_queue_draw(a->area); }

static void cb_mark_toggle(GtkToggleToolButton *b, App *a)
{
    if (a->filling) return;
    int on = gtk_toggle_tool_button_get_active(b);
    if (on && !editable(a)) { update_mode(a); return; }
    a->mark = on;
    if (a->mark && a->view != VIEW_FRAME) set_view(a, VIEW_FRAME);
    update_mode(a);
    gtk_widget_grab_focus(a->area);
}

/* El nombre del menú sin el subrayado, más la tecla: el tooltip del botón. */
static void tool_tip(GtkToolItem *it, const char *label, const char *key)
{
    char t[200];
    int n = 0;
    for (const char *p = label; *p && n < (int)sizeof t - 1; p++)
        if (*p != '_') t[n++] = *p;
    t[n] = 0;
    if (n >= 3 && !strcmp(t + n - 3, "…")) t[n -= 3] = 0;
    if (key) snprintf(t + n, sizeof t - (size_t)n, " (%s)", key);
    gtk_tool_item_set_tooltip_text(it, t);
}

static GtkToolItem *tool(GtkWidget *tb, const char *stock, const char *label, const char *key, GCallback cb, App *a)
{
    GtkToolItem *it = gtk_tool_button_new_from_stock(stock);
    char t[200];
    int n = 0;
    for (const char *p = label; *p && n < (int)sizeof t - 1; p++)
        if (*p != '_') t[n++] = *p;
    t[n] = 0;
    gtk_tool_button_set_label(GTK_TOOL_BUTTON(it), t);
    tool_tip(it, label, key);
    g_signal_connect(it, "clicked", cb, a);
    gtk_toolbar_insert(GTK_TOOLBAR(tb), it, -1);
    return it;
}

static void tool_sep(GtkWidget *tb) { gtk_toolbar_insert(GTK_TOOLBAR(tb), gtk_separator_tool_item_new(), -1); }

static GtkWidget *build_toolbar(App *a)
{
    GtkWidget *tb = gtk_toolbar_new();
    gtk_toolbar_set_show_arrow(GTK_TOOLBAR(tb), TRUE);
    tool(tb, GTK_STOCK_NEW, _("_Nueva observación…"), "N", G_CALLBACK(cb_new_obs), a);
    tool(tb, GTK_STOCK_OPEN, _("_Importar imágenes…"), "I", G_CALLBACK(cb_import), a);
    tool_sep(tb);
    tool(tb, "hg-frame", _("_Cuadro"), "1", G_CALLBACK(cb_view_frame), a);
    tool(tb, "hg-disk", _("_Disco"), "2", G_CALLBACK(cb_view_disk), a);
    tool_sep(tb);
    tool(tb, GTK_STOCK_ZOOM_IN, _("Acercar"), "+", G_CALLBACK(cb_zoom_in), a);
    tool(tb, GTK_STOCK_ZOOM_OUT, _("Alejar"), "−", G_CALLBACK(cb_zoom_out), a);
    tool(tb, GTK_STOCK_ZOOM_FIT, _("Encuadrar"), "0", G_CALLBACK(cb_zoom_fit), a);
    tool_sep(tb);
    tool(tb, "hg-limb", _("Buscar el _limbo"), "L", G_CALLBACK(cb_limb), a);
    tool(tb, "hg-limb-all", _("Limbo en _todos los cuadros"), _("Mayús+L"), G_CALLBACK(cb_limb_all), a);
    tool_sep(tb);
    GtkToolItem *mk = gtk_toggle_tool_button_new_from_stock("hg-mark");
    gtk_tool_button_set_label(GTK_TOOL_BUTTON(mk), _("Marcar"));
    tool_tip(mk, _("Marcar manchas"), "M");
    g_signal_connect(mk, "toggled", G_CALLBACK(cb_mark_toggle), a);
    gtk_toolbar_insert(GTK_TOOLBAR(tb), mk, -1);
    a->mark_btn = GTK_WIDGET(mk);
    tool(tb, "hg-group", _("_Grupo nuevo"), "G", G_CALLBACK(cb_new_group), a);
    tool(tb, "hg-merge", _("_Unir grupos…"), "U", G_CALLBACK(cb_merge), a);
    tool(tb, "hg-delete", _("_Borrar la mancha seleccionada"), "X", G_CALLBACK(cb_delete_spot), a);
    tool_sep(tb);
    tool(tb, "hg-note", _("Agregar _nota…"), "A", G_CALLBACK(cb_note), a);
    tool(tb, "hg-seal", _("_Sellar la observación…"), "C", G_CALLBACK(cb_seal), a);
    sculptor_toolbar_apply(tb, 0);   /* 20 px, solo íconos: criterio de la familia (sin visión nocturna todavía) */
    return tb;
}

static void build(App *a)
{
    a->win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(a->win), "Sculptor Heliographia");
    gtk_window_set_default_size(GTK_WINDOW(a->win), 1280, 800);
    g_signal_connect(a->win, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    g_signal_connect(a->win, "key-press-event", G_CALLBACK(on_key), a);

    GtkWidget *vb = gtk_vbox_new(FALSE, 0);
    gtk_container_add(GTK_CONTAINER(a->win), vb);
    hg_icons_init();

    /* menú */
    GtkWidget *bar = gtk_menu_bar_new(), *m;
    m = submenu(bar, _("_Archivo"));
    menu_item(m, _("_Nueva observación…"), "N", G_CALLBACK(cb_new_obs), a);
    menu_item(m, _("_Importar imágenes…"), "I", G_CALLBACK(cb_import), a);
    menu_item(m, _("Apilar un _video…"), "V", G_CALLBACK(cb_video), a);
    menu_item(m, _("_Quitar el cuadro actual"), NULL, G_CALLBACK(cb_remove_frame), a);
    gtk_menu_shell_append(GTK_MENU_SHELL(m), gtk_separator_menu_item_new());
    menu_item(m, _("_Salir"), "Ctrl+Q", G_CALLBACK(cb_quit), a);
    m = submenu(bar, _("_Observación"));
    menu_item(m, _("Buscar el _limbo"), "L", G_CALLBACK(cb_limb), a);
    menu_item(m, _("Limbo en _todos los cuadros"), _("Mayús+L"), G_CALLBACK(cb_limb_all), a);
    gtk_menu_shell_append(GTK_MENU_SHELL(m), gtk_separator_menu_item_new());
    menu_item(m, _("_Grupo nuevo"), "G", G_CALLBACK(cb_new_group), a);
    menu_item(m, _("_Unir grupos…"), "U", G_CALLBACK(cb_merge), a);
    menu_item(m, _("_Renumerar grupos"), "R", G_CALLBACK(cb_renumber), a);
    menu_item(m, _("_Borrar la mancha seleccionada"), "X", G_CALLBACK(cb_delete_spot), a);
    gtk_menu_shell_append(GTK_MENU_SHELL(m), gtk_separator_menu_item_new());
    menu_item(m, _("_Sellar la observación…"), "C", G_CALLBACK(cb_seal), a);
    menu_item(m, _("Agregar _nota…"), "A", G_CALLBACK(cb_note), a);
    gtk_menu_shell_append(GTK_MENU_SHELL(m), gtk_separator_menu_item_new());
    menu_item(m, _("_Instrumentos…"), NULL, G_CALLBACK(cb_instruments), a);
    m = submenu(bar, _("_Ver"));
    menu_item(m, _("_Cuadro"), "1", G_CALLBACK(cb_view_frame), a);
    menu_item(m, _("_Disco"), "2", G_CALLBACK(cb_view_disk), a);
    menu_item(m, _("Apilados _realzados"), "W", G_CALLBACK(cb_toggle_enh), a);
    gtk_menu_shell_append(GTK_MENU_SHELL(m), gtk_separator_menu_item_new());
    GtkWidget *th = gtk_check_menu_item_new_with_mnemonic(_("Tema clásico _Unix"));
    gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(th), a->classic_theme);
    g_signal_connect(th, "toggled", G_CALLBACK(cb_theme), a);
    gtk_menu_shell_append(GTK_MENU_SHELL(m), th);
    menu_item(m, _("_Idioma…"), NULL, G_CALLBACK(cb_language), a);
    m = submenu(bar, _("Ay_uda"));
    menu_item(m, _("_Guía de uso"), NULL, G_CALLBACK(cb_help), a);
    menu_item(m, _("_Teclas"), "F1", G_CALLBACK(cb_keys), a);
    menu_item(m, _("_Acerca de Heliographia"), NULL, G_CALLBACK(cb_about), a);
    gtk_box_pack_start(GTK_BOX(vb), bar, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vb), build_toolbar(a), FALSE, FALSE, 0);

    a->paned_l = gtk_hpaned_new();
    gtk_box_pack_start(GTK_BOX(vb), a->paned_l, TRUE, TRUE, 0);

    /* izquierda: fichas y cuadros */
    a->notebook = gtk_notebook_new();
    gtk_widget_set_can_focus(a->notebook, FALSE);
    GtkWidget *lv = gtk_vbox_new(FALSE, 2);
    a->group_combo = gtk_combo_box_new_text();
    const char *gb[] = { _("Agrupar por fecha"), _("Agrupar por instrumento"), _("Agrupar por banda"), _("Agrupar por rotación de Carrington") };
    for (int i = 0; i < 4; i++) gtk_combo_box_append_text(GTK_COMBO_BOX(a->group_combo), gb[i]);
    gtk_combo_box_set_active(GTK_COMBO_BOX(a->group_combo), a->group_by < 0 || a->group_by > 3 ? 0 : a->group_by);
    g_signal_connect(a->group_combo, "changed", G_CALLBACK(on_group_by), a);
    gtk_box_pack_start(GTK_BOX(lv), a->group_combo, FALSE, FALSE, 0);
    a->cards = gtk_tree_store_new(CARD_N, GDK_TYPE_PIXBUF, G_TYPE_STRING, G_TYPE_STRING);
    a->cards_view = pix_text_view(GTK_TREE_MODEL(a->cards), CARD_PIX, CARD_TEXT);
    g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(a->cards_view)), "changed", G_CALLBACK(on_card_selected), a);
    gtk_box_pack_start(GTK_BOX(lv), scrolled(a->cards_view), TRUE, TRUE, 0);
    gtk_notebook_append_page(GTK_NOTEBOOK(a->notebook), lv, gtk_label_new(_("Fichas")));

    GtkWidget *fv = gtk_vbox_new(FALSE, 2);
    a->frames = gtk_list_store_new(FR_N, GDK_TYPE_PIXBUF, G_TYPE_STRING, G_TYPE_INT);
    a->frames_view = pix_text_view(GTK_TREE_MODEL(a->frames), FR_PIX, FR_TEXT);
    g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(a->frames_view)), "changed", G_CALLBACK(on_frame_selected), a);
    gtk_box_pack_start(GTK_BOX(fv), scrolled(a->frames_view), TRUE, TRUE, 0);
    GtkWidget *fb = gtk_hbox_new(TRUE, 2);
    gtk_box_pack_start(GTK_BOX(fb), button(_("Importar (I)"), G_CALLBACK(cb_import), a), TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(fb), button(_("Quitar"), G_CALLBACK(cb_remove_frame), a), TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(fv), fb, FALSE, FALSE, 0);
    gtk_notebook_append_page(GTK_NOTEBOOK(a->notebook), fv, gtk_label_new(_("Cuadros")));
    gtk_widget_set_size_request(a->notebook, 270, -1);
    gtk_paned_pack1(GTK_PANED(a->paned_l), a->notebook, FALSE, FALSE);

    a->paned_r = gtk_hpaned_new();
    gtk_paned_pack2(GTK_PANED(a->paned_l), a->paned_r, TRUE, FALSE);

    /* centro */
    GtkWidget *cv = gtk_vbox_new(FALSE, 2);
    a->title_label = gtk_label_new(NULL);
    gtk_misc_set_alignment(GTK_MISC(a->title_label), 0, 0.5);
    gtk_misc_set_padding(GTK_MISC(a->title_label), 6, 3);
    gtk_label_set_ellipsize(GTK_LABEL(a->title_label), PANGO_ELLIPSIZE_END);
    gtk_box_pack_start(GTK_BOX(cv), a->title_label, FALSE, FALSE, 0);
    a->area = gtk_drawing_area_new();
    gtk_widget_set_can_focus(a->area, TRUE);
    gtk_widget_add_events(a->area, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK |
                                       GDK_SCROLL_MASK);
    g_signal_connect(a->area, "expose-event", G_CALLBACK(on_expose), a);
    g_signal_connect(a->area, "button-press-event", G_CALLBACK(on_button), a);
    g_signal_connect(a->area, "button-release-event", G_CALLBACK(on_button), a);
    g_signal_connect(a->area, "motion-notify-event", G_CALLBACK(on_motion), a);
    g_signal_connect(a->area, "scroll-event", G_CALLBACK(on_scroll), a);
    GtkWidget *af = gtk_frame_new(NULL);
    gtk_frame_set_shadow_type(GTK_FRAME(af), GTK_SHADOW_IN);
    gtk_container_add(GTK_CONTAINER(af), a->area);
    gtk_box_pack_start(GTK_BOX(cv), af, TRUE, TRUE, 0);
    gtk_paned_pack1(GTK_PANED(a->paned_r), cv, TRUE, FALSE);

    /* derecha */
    GtkWidget *rv = gtk_vbox_new(FALSE, 4);
    gtk_container_set_border_width(GTK_CONTAINER(rv), 3);
    GtkWidget *lb = gtk_vbox_new(FALSE, 3);
    a->limb_label = gtk_label_new(NULL);
    gtk_misc_set_alignment(GTK_MISC(a->limb_label), 0, 0);
    gtk_box_pack_start(GTK_BOX(lb), a->limb_label, FALSE, FALSE, 0);
    a->fixed_check = gtk_check_button_new_with_label(_("Radio fijo (efeméride y escala)"));
    gtk_widget_set_can_focus(a->fixed_check, FALSE);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(a->fixed_check), TRUE);
    gtk_box_pack_start(GTK_BOX(lb), a->fixed_check, FALSE, FALSE, 0);
    GtkWidget *hb = gtk_hbox_new(TRUE, 2);
    gtk_box_pack_start(GTK_BOX(hb), button(_("Buscar (L)"), G_CALLBACK(cb_limb), a), TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(hb), button(_("Todos (⇧L)"), G_CALLBACK(cb_limb_all), a), TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(lb), hb, FALSE, FALSE, 0);
    a->calib_btn = button(_("Usar la escala"), G_CALLBACK(cb_calibrate), a);
    gtk_widget_set_no_show_all(a->calib_btn, TRUE);
    gtk_box_pack_start(GTK_BOX(lb), a->calib_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(rv), frame_box(_("Limbo"), lb), FALSE, FALSE, 0);

    a->preset_combo = gtk_combo_box_new_text();
    const char *pr[] = { _("Normal (1 – 99.9 %)"), _("Suave (0.1 – 99.99 %)"), _("Mínimo – máximo"), _("Brillante (0.5 – 99.95 %)") };
    for (int i = 0; i < 4; i++) gtk_combo_box_append_text(GTK_COMBO_BOX(a->preset_combo), pr[i]);
    gtk_combo_box_set_active(GTK_COMBO_BOX(a->preset_combo), 0);
    gtk_widget_set_can_focus(a->preset_combo, FALSE);
    g_signal_connect(a->preset_combo, "changed", G_CALLBACK(on_preset), a);
    gtk_box_pack_start(GTK_BOX(rv), frame_box(_("Imagen"), a->preset_combo), FALSE, FALSE, 0);

    GtkWidget *gb2 = gtk_vbox_new(FALSE, 3);
    a->groups = gtk_list_store_new(GR_N, G_TYPE_INT, G_TYPE_STRING);
    a->groups_view = pix_text_view(GTK_TREE_MODEL(a->groups), -1, GR_TEXT);
    g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(a->groups_view)), "changed", G_CALLBACK(on_group_selected), a);
    gtk_box_pack_start(GTK_BOX(gb2), scrolled(a->groups_view), TRUE, TRUE, 0);
    hb = gtk_hbox_new(TRUE, 2);
    gtk_box_pack_start(GTK_BOX(hb), button(_("Nuevo (G)"), G_CALLBACK(cb_new_group), a), TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(hb), button(_("Unir (U)"), G_CALLBACK(cb_merge), a), TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(hb), button(_("Borrar (X)"), G_CALLBACK(cb_delete_spot), a), TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(gb2), hb, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(rv), frame_box(_("Grupos"), gb2), TRUE, TRUE, 0);

    GtkWidget *tb = gtk_vbox_new(FALSE, 3);
    a->totals_label = gtk_label_new(NULL);
    gtk_label_set_justify(GTK_LABEL(a->totals_label), GTK_JUSTIFY_CENTER);
    gtk_box_pack_start(GTK_BOX(tb), a->totals_label, FALSE, FALSE, 2);
    a->seal_label = gtk_label_new(NULL);
    gtk_label_set_justify(GTK_LABEL(a->seal_label), GTK_JUSTIFY_CENTER);
    gtk_box_pack_start(GTK_BOX(tb), a->seal_label, FALSE, FALSE, 0);
    hb = gtk_hbox_new(TRUE, 2);
    gtk_box_pack_start(GTK_BOX(hb), button(_("Sellar (C)"), G_CALLBACK(cb_seal), a), TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(hb), button(_("Nota (A)"), G_CALLBACK(cb_note), a), TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(tb), hb, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(rv), frame_box(_("Número de Wolf"), tb), FALSE, FALSE, 0);
    gtk_widget_set_size_request(rv, 250, -1);
    gtk_paned_pack2(GTK_PANED(a->paned_r), rv, FALSE, FALSE);

    /* abajo */
    GtkWidget *sb = gtk_hbox_new(FALSE, 8);
    a->info_label = gtk_label_new("");
    gtk_misc_set_alignment(GTK_MISC(a->info_label), 0, 0.5);
    gtk_label_set_ellipsize(GTK_LABEL(a->info_label), PANGO_ELLIPSIZE_END);
    a->mode_label = gtk_label_new("");
    gtk_box_pack_start(GTK_BOX(sb), a->info_label, TRUE, TRUE, 4);
    gtk_box_pack_end(GTK_BOX(sb), a->mode_label, FALSE, FALSE, 4);
    GtkWidget *sf = gtk_frame_new(NULL);
    gtk_frame_set_shadow_type(GTK_FRAME(sf), GTK_SHADOW_IN);
    gtk_container_add(GTK_CONTAINER(sf), sb);
    gtk_box_pack_start(GTK_BOX(vb), sf, FALSE, FALSE, 0);
}

static void load_theme(App *a, const char *exe)
{
    if (!a->classic_theme) return;
    char *dir = g_path_get_dirname(exe);
    char *local = g_build_filename(dir, "data", "themes", "classic.gtkrc", NULL);
    char top[1024];
    if (g_file_test(local, G_FILE_TEST_EXISTS)) gtk_rc_parse(local);
    else if (sas_prog_dir(top, sizeof top)) {      /* Windows: …\share\heliographia, junto a bin\ */
        char *rc = g_build_filename(top, "share", "heliographia", "themes", "classic.gtkrc", NULL);
        gtk_rc_parse(rc);
        g_free(rc);
    } else gtk_rc_parse(DATADIR "/themes/classic.gtkrc");
    g_free(local);
    g_free(dir);
}

int main(int argc, char **argv)
{
    sas_crash_handler("heliographia"); /* Windows: si se cae, dice dónde */
    sas_args_utf8(&argc, &argv);      /* Windows: los nombres de archivo con tildes, en UTF-8 */
    i18n_init(LOCALEDIR);
    for (int i = 1; i + 1 < argc; i++)
        if (!strcmp(argv[i], "--data")) hg_set_data_dir(argv[i + 1]);
    hg_frame_init();
    if (hg_cli_wants(argc, argv)) { sas_attach_console(); return hg_cli_run(argc, argv); }

    App *a = g_new0(App, 1);
    a->cur = -1;
    config_load(a);
    load_theme(a, argv[0]);
    gtk_init(&argc, &argv);
    app_icon_init();
    const SplashText st = { "Heliographia", "Solar observing: Wolf number, heliographic mapping of sunspots and rotation", HG_VERSION };
    splash_show(splash_png, sizeof splash_png, &st);
    splash_step(0.3, _("Leyendo los instrumentos…"));
    char ip[1200];
    snprintf(ip, sizeof ip, "%s/instruments.json", hg_data_dir());
    hg_instruments_load(ip, &a->instr);
    splash_step(0.6, _("Armando la ventana…"));
    build(a);
    splash_close();
    gtk_widget_show_all(a->win);
    app_refresh_cards(a);
    int n;
    char **v = hg_obs_list(hg_data_dir(), &n);
    if (n > 0) app_open_obs(a, v[0]);
    else refresh_side(a);
    hg_strv_free(v, n);
    if (n > 0) app_refresh_cards(a);
    status(a, _("Heliographia %s — F1 muestra las teclas"), HG_VERSION);
    gtk_main();
    hg_obs_free(a->obs);
    free_frame(a);
    hg_instruments_free(&a->instr);
    g_free(a);
    return 0;
}
