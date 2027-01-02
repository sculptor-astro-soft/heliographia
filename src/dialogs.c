/* Heliographia — diálogos: instrumentos, observación nueva, notas, teclas.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "about.h"
#include "app.h"
#include "session.h"
#include "version.h"
#include "../core/ephem.h"
#include "i18n.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../core/sas_compat.h"

void hg_message(App *a, GtkMessageType t, const char *fmt, ...)
{
    char s[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    GtkWidget *d = gtk_message_dialog_new(GTK_WINDOW(a->win), GTK_DIALOG_MODAL, t, GTK_BUTTONS_CLOSE, "%s", s);
    gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
}

int hg_confirm(App *a, const char *fmt, ...)
{
    char s[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    GtkWidget *d = gtk_message_dialog_new(GTK_WINDOW(a->win), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION,
                                          GTK_BUTTONS_OK_CANCEL, "%s", s);
    int r = gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_OK;
    gtk_widget_destroy(d);
    return r;
}

void hg_instruments_store(App *a)
{
    char p[1200];
    snprintf(p, sizeof p, "%s/instruments.json", hg_data_dir());
    if (hg_instruments_save(p, &a->instr) != 0) hg_message(a, GTK_MESSAGE_ERROR, _("No se pudo guardar %s"), p);
}

/* ---------- tabla de formulario ---------- */

static GtkWidget *row(GtkWidget *table, int r, const char *label, GtkWidget *w)
{
    GtkWidget *l = gtk_label_new(label);
    gtk_misc_set_alignment(GTK_MISC(l), 1, 0.5);
    gtk_table_attach(GTK_TABLE(table), l, 0, 1, r, r + 1, GTK_FILL, GTK_FILL, 4, 2);
    gtk_table_attach(GTK_TABLE(table), w, 1, 2, r, r + 1, GTK_EXPAND | GTK_FILL, GTK_FILL, 4, 2);
    return w;
}

static GtkWidget *spin(double lo, double hi, double step, int digits)
{
    GtkWidget *s = gtk_spin_button_new_with_range(lo, hi, step);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(s), (guint)digits);
    return s;
}

/* ---------- instrumentos ---------- */

typedef struct {
    App *a;
    GtkListStore *store;
    GtkWidget *list, *name, *aperture, *focal, *pixel, *scale, *sw, *sh, *filter, *band, *method, *mirror, *k, *kprov;
    GtkWidget *scale_info;
    int sel;
    int loading;
} InstrDlg;

static void instr_fill_list(InstrDlg *d)
{
    d->loading = 1;
    gtk_list_store_clear(d->store);
    for (int i = 0; i < d->a->instr.n; i++) {
        GtkTreeIter it;
        gtk_list_store_append(d->store, &it);
        gtk_list_store_set(d->store, &it, 0, d->a->instr.v[i].name[0] ? d->a->instr.v[i].name : d->a->instr.v[i].id, 1, i, -1);
    }
    if (d->sel >= 0 && d->sel < d->a->instr.n) {
        GtkTreePath *p = gtk_tree_path_new_from_indices(d->sel, -1);
        gtk_tree_selection_select_path(gtk_tree_view_get_selection(GTK_TREE_VIEW(d->list)), p);
        gtk_tree_path_free(p);
    }
    d->loading = 0;
}

static void instr_update_scale(InstrDlg *d)
{
    HgInstrument t;
    hg_instrument_default(&t);
    t.focal_mm = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->focal));
    t.pixel_um = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->pixel));
    t.scale = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->scale));
    double sc = hg_instrument_scale(&t);
    char s[160];
    if (sc > 0) {
        HgSunEphem e;
        hg_sun_ephem(hg_jd_now(), &e);
        snprintf(s, sizeof s, _("%.4f″/px → el disco mide hoy %.0f px de diámetro"), sc, 2 * e.sd_arcsec / sc);
    } else snprintf(s, sizeof s, _("escala desconocida: el limbo se ajusta con radio libre"));
    gtk_label_set_text(GTK_LABEL(d->scale_info), s);
}

static void instr_load_form(InstrDlg *d)
{
    d->loading = 1;
    HgInstrument def, *in = &def;
    hg_instrument_default(&def);
    if (d->sel >= 0 && d->sel < d->a->instr.n) in = &d->a->instr.v[d->sel];
    gtk_entry_set_text(GTK_ENTRY(d->name), in->name);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->aperture), in->aperture_mm);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->focal), in->focal_mm);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->pixel), in->pixel_um);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->scale), in->scale);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->sw), in->sensor_w);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->sh), in->sensor_h);
    gtk_entry_set_text(GTK_ENTRY(d->filter), in->filter);
    gtk_combo_box_set_active(GTK_COMBO_BOX(d->band), in->band);
    gtk_combo_box_set_active(GTK_COMBO_BOX(d->method), in->method);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(d->mirror), in->mirror);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->k), in->k);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(d->kprov), in->k_provisional);
    instr_update_scale(d);
    d->loading = 0;
}

static void instr_read_form(InstrDlg *d, HgInstrument *in)
{
    snprintf(in->name, sizeof in->name, "%s", gtk_entry_get_text(GTK_ENTRY(d->name)));
    in->aperture_mm = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->aperture));
    in->focal_mm = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->focal));
    in->pixel_um = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->pixel));
    in->scale = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->scale));
    in->sensor_w = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(d->sw));
    in->sensor_h = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(d->sh));
    snprintf(in->filter, sizeof in->filter, "%s", gtk_entry_get_text(GTK_ENTRY(d->filter)));
    in->band = (HgBand)gtk_combo_box_get_active(GTK_COMBO_BOX(d->band));
    in->method = (HgMethod)gtk_combo_box_get_active(GTK_COMBO_BOX(d->method));
    in->mirror = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(d->mirror));
    in->k = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->k));
    in->k_provisional = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(d->kprov));
}

static void instr_selected(GtkTreeSelection *s, InstrDlg *d)
{
    if (d->loading) return;
    GtkTreeModel *m;
    GtkTreeIter it;
    if (!gtk_tree_selection_get_selected(s, &m, &it)) return;
    gtk_tree_model_get(m, &it, 1, &d->sel, -1);
    instr_load_form(d);
}

static void instr_changed(GtkWidget *w, InstrDlg *d)
{
    (void)w;
    if (!d->loading) instr_update_scale(d);
}

void hg_instruments_dialog(App *a)
{
    InstrDlg d = { 0 };
    d.a = a;
    d.sel = a->instr.n ? 0 : -1;
    if (a->obs) for (int i = 0; i < a->instr.n; i++) if (!strcmp(a->instr.v[i].id, a->obs->instrument)) d.sel = i;
    GtkWidget *dlg = gtk_dialog_new_with_buttons(_("Instrumentos"), GTK_WINDOW(a->win), GTK_DIALOG_MODAL, NULL);
    GtkWidget *b_new = gtk_dialog_add_button(GTK_DIALOG(dlg), _("Nuevo"), 1);
    gtk_dialog_add_button(GTK_DIALOG(dlg), _("Borrar"), 2);
    gtk_dialog_add_button(GTK_DIALOG(dlg), GTK_STOCK_SAVE, 3);
    gtk_dialog_add_button(GTK_DIALOG(dlg), GTK_STOCK_CLOSE, GTK_RESPONSE_CLOSE);
    (void)b_new;
    gtk_window_set_default_size(GTK_WINDOW(dlg), 760, 440);
    GtkWidget *hb = gtk_hbox_new(FALSE, 8);
    gtk_container_set_border_width(GTK_CONTAINER(hb), 6);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), hb, TRUE, TRUE, 0);

    d.store = gtk_list_store_new(2, G_TYPE_STRING, G_TYPE_INT);
    d.list = gtk_tree_view_new_with_model(GTK_TREE_MODEL(d.store));
    gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(d.list), FALSE);
    gtk_tree_view_append_column(GTK_TREE_VIEW(d.list),
        gtk_tree_view_column_new_with_attributes("", gtk_cell_renderer_text_new(), "text", 0, NULL));
    g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(d.list)), "changed", G_CALLBACK(instr_selected), &d);
    GtkWidget *sc = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sc), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(sc), GTK_SHADOW_IN);
    gtk_container_add(GTK_CONTAINER(sc), d.list);
    gtk_widget_set_size_request(sc, 250, -1);
    gtk_box_pack_start(GTK_BOX(hb), sc, FALSE, TRUE, 0);

    GtkWidget *t = gtk_table_new(14, 2, FALSE);
    gtk_box_pack_start(GTK_BOX(hb), t, TRUE, TRUE, 0);
    int r = 0;
    d.name = row(t, r++, _("Nombre"), gtk_entry_new());
    gtk_entry_set_width_chars(GTK_ENTRY(d.name), 36);
    d.aperture = row(t, r++, _("Abertura (mm)"), spin(0, 2000, 1, 0));
    d.focal = row(t, r++, _("Focal (mm)"), spin(0, 50000, 1, 0));
    d.pixel = row(t, r++, _("Píxel (µm)"), spin(0, 50, 0.01, 2));
    d.scale = row(t, r++, _("Escala medida (″/px, 0 = calcular)"), spin(0, 100, 0.0001, 4));
    d.scale_info = gtk_label_new("");
    gtk_misc_set_alignment(GTK_MISC(d.scale_info), 0, 0.5);
    gtk_table_attach(GTK_TABLE(t), d.scale_info, 1, 2, r, r + 1, GTK_FILL, GTK_FILL, 4, 0); r++;
    d.sw = row(t, r++, _("Sensor ancho (px, 0 = no controlar)"), spin(0, 100000, 1, 0));
    d.sh = row(t, r++, _("Sensor alto (px)"), spin(0, 100000, 1, 0));
    d.filter = row(t, r++, _("Filtro"), gtk_entry_new());
    d.band = row(t, r++, _("Banda"), gtk_combo_box_new_text());
    for (int i = 0; i < HG_BAND_COUNT; i++)
        gtk_combo_box_append_text(GTK_COMBO_BOX(d.band), hg_band_name((HgBand)i));
    d.method = row(t, r++, _("Método"), gtk_combo_box_new_text());
    for (int i = 0; i < HG_METHOD_COUNT; i++)
        gtk_combo_box_append_text(GTK_COMBO_BOX(d.method), hg_method_name((HgMethod)i));
    d.mirror = row(t, r++, "", gtk_check_button_new_with_label(_("Imagen espejada (diagonal)")));
    d.k = row(t, r++, _("Constante k"), spin(0, 10, 0.001, 3));
    d.kprov = row(t, r++, "", gtk_check_button_new_with_label(_("k provisional (hasta ajustarla con varias observaciones)")));
    GtkWidget *note = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(note), _("<small>El filtro y la banda son parte del instrumento: cada combinación "
                                          "óptica tiene su propia k.\nLuz blanca y continuo dan número de Wolf; "
                                          "H-alfa y Ca II K no.</small>"));
    gtk_misc_set_alignment(GTK_MISC(note), 0, 0.5);
    gtk_table_attach(GTK_TABLE(t), note, 0, 2, r, r + 1, GTK_FILL, GTK_FILL, 4, 6);
    g_signal_connect(d.focal, "value-changed", G_CALLBACK(instr_changed), &d);
    g_signal_connect(d.pixel, "value-changed", G_CALLBACK(instr_changed), &d);
    g_signal_connect(d.scale, "value-changed", G_CALLBACK(instr_changed), &d);

    instr_fill_list(&d);
    instr_load_form(&d);
    gtk_widget_show_all(dlg);
    for (;;) {
        int resp = gtk_dialog_run(GTK_DIALOG(dlg));
        if (resp == 1) {                           /* nuevo */
            d.sel = -1;
            gtk_tree_selection_unselect_all(gtk_tree_view_get_selection(GTK_TREE_VIEW(d.list)));
            instr_load_form(&d);
            gtk_widget_grab_focus(d.name);
        } else if (resp == 2) {                    /* borrar */
            if (d.sel < 0) continue;
            if (!hg_confirm(a, _("¿Borrar «%s»?\n\nLas observaciones hechas con él conservan su copia del instrumento."),
                            a->instr.v[d.sel].name))
                continue;
            hg_instruments_remove(&a->instr, a->instr.v[d.sel].id);
            hg_instruments_store(a);
            d.sel = a->instr.n ? 0 : -1;
            instr_fill_list(&d);
            instr_load_form(&d);
        } else if (resp == 3) {                    /* guardar */
            HgInstrument in;
            if (d.sel >= 0) in = a->instr.v[d.sel];
            else hg_instrument_default(&in);
            instr_read_form(&d, &in);
            if (!in.name[0]) { hg_message(a, GTK_MESSAGE_WARNING, _("Poné un nombre al instrumento.")); continue; }
            if (d.sel < 0) hg_instrument_make_id(&a->instr, in.name, in.id, sizeof in.id);
            HgInstrument *saved = hg_instruments_add(&a->instr, &in);
            hg_instruments_store(a);
            d.sel = (int)(saved - a->instr.v);
            /* La observación abierta y sin sellar toma los cambios de su instrumento. */
            if (a->obs && !a->obs->sealed && !strcmp(a->obs->instrument, in.id)) {
                a->obs->instr = in;
                app_changed(a);
            }
            instr_fill_list(&d);
        } else break;
    }
    gtk_widget_destroy(dlg);
    g_object_unref(d.store);
}

/* ---------- observación nueva ---------- */

int hg_new_obs_dialog(App *a)
{
    if (!a->instr.n) {
        hg_message(a, GTK_MESSAGE_INFO, _("Primero cargá un instrumento: telescopio, cámara o celular, filtro y banda."));
        hg_instruments_dialog(a);
        if (!a->instr.n) return 0;
    }
    GtkWidget *dlg = gtk_dialog_new_with_buttons(_("Observación nueva"), GTK_WINDOW(a->win), GTK_DIALOG_MODAL,
                                                 GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL, _("Crear"), GTK_RESPONSE_OK, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
    GtkWidget *t = gtk_table_new(7, 2, FALSE);
    gtk_container_set_border_width(GTK_CONTAINER(t), 8);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), t, TRUE, TRUE, 0);
    char now[40];
    hg_fmt_iso(hg_jd_now(), now, sizeof now, ' ');
    int r = 0;
    GtkWidget *date = row(t, r++, _("Fecha y hora (UT)"), gtk_entry_new());
    gtk_entry_set_text(GTK_ENTRY(date), now);
    gtk_entry_set_activates_default(GTK_ENTRY(date), TRUE);
    GtkWidget *instr = row(t, r++, _("Instrumento"), gtk_combo_box_new_text());
    int act = 0;
    for (int i = 0; i < a->instr.n; i++) {
        gtk_combo_box_append_text(GTK_COMBO_BOX(instr), a->instr.v[i].name);
        if (a->obs && !strcmp(a->obs->instrument, a->instr.v[i].id)) act = i;
    }
    gtk_combo_box_set_active(GTK_COMBO_BOX(instr), act);
    GtkWidget *obs = row(t, r++, _("Observador"), gtk_entry_new());
    gtk_entry_set_text(GTK_ENTRY(obs), a->observer);
    GtkWidget *seeing = row(t, r++, _("Seeing (1–5, 0 = sin dato)"), spin(0, 5, 1, 0));
    GtkWidget *transp = row(t, r++, _("Transparencia (1–5)"), spin(0, 5, 1, 0));
    GtkWidget *note = row(t, r++, _("Nota"), gtk_entry_new());
    GtkWidget *hint = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(hint), _("<small>Una observación usa un solo instrumento. Con otro instrumento el mismo "
                                          "día, creá otra observación.</small>"));
    gtk_table_attach(GTK_TABLE(t), hint, 0, 2, r, r + 1, GTK_FILL, GTK_FILL, 4, 6);
    gtk_widget_show_all(dlg);
    int made = 0;
    while (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
        double jd;
        if (!hg_parse_iso(gtk_entry_get_text(GTK_ENTRY(date)), &jd)) {
            hg_message(a, GTK_MESSAGE_WARNING, _("Fecha inválida. Usá 2026-12-01 13:45 (hora universal)."));
            continue;
        }
        int i = gtk_combo_box_get_active(GTK_COMBO_BOX(instr));
        if (i < 0) continue;
        snprintf(a->observer, sizeof a->observer, "%s", gtk_entry_get_text(GTK_ENTRY(obs)));
        app_config_save(a);
        HgObs *o = hg_obs_new(hg_data_dir(), jd, &a->instr.v[i], a->observer);
        o->seeing = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(seeing));
        o->transparency = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(transp));
        snprintf(o->note, sizeof o->note, "%s", gtk_entry_get_text(GTK_ENTRY(note)));
        char err[256];
        if (hg_save(o, err, sizeof err) != 0) {
            hg_message(a, GTK_MESSAGE_ERROR, _("No se pudo crear la observación: %s"), err);
            hg_obs_free(o);
            continue;
        }
        char dir[1024];
        snprintf(dir, sizeof dir, "%s", o->dir);
        hg_obs_free(o);
        gtk_widget_destroy(dlg);
        dlg = NULL;
        app_open_obs(a, dir);
        app_refresh_cards(a);
        made = 1;
        break;
    }
    if (dlg) gtk_widget_destroy(dlg);
    return made;
}

/* ---------- nota ---------- */

void hg_note_dialog(App *a)
{
    if (!a->obs) return;
    GtkWidget *dlg = gtk_dialog_new_with_buttons(a->obs->sealed ? _("Nota agregada después del sello") : _("Nota de la observación"),
                                                 GTK_WINDOW(a->win), GTK_DIALOG_MODAL, GTK_STOCK_CANCEL,
                                                 GTK_RESPONSE_CANCEL, GTK_STOCK_ADD, GTK_RESPONSE_OK, NULL);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 460, 220);
    GtkWidget *tv = gtk_text_view_new();
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(tv), GTK_WRAP_WORD);
    GtkWidget *sc = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sc), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(sc), GTK_SHADOW_IN);
    gtk_container_add(GTK_CONTAINER(sc), tv);
    gtk_container_set_border_width(GTK_CONTAINER(sc), 6);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), sc, TRUE, TRUE, 0);
    gtk_widget_show_all(dlg);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
        GtkTextBuffer *b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(tv));
        GtkTextIter s, e;
        gtk_text_buffer_get_bounds(b, &s, &e);
        char *txt = gtk_text_buffer_get_text(b, &s, &e, FALSE);
        if (txt && txt[0] && hg_obs_add_note(a->obs, txt) == 0) {
            app_changed(a);
            app_refresh_cards(a);
        }
        g_free(txt);
    }
    gtk_widget_destroy(dlg);
}

/* ---------- teclas y acerca de ---------- */

void hg_keys_dialog(App *a)
{
    static const char *K[][2] = {
        { "N", N_("observación nueva") }, { "I", N_("importar imágenes de la sesión") },
        { "V", N_("apilar un video (SER, AVI o secuencia) y agregarlo como un cuadro") },
        { "W", N_("ver los apilados realzados o sin realzar") },
        { N_("Tab / Mayús+Tab"), N_("cuadro siguiente / anterior") }, { "1 / 2", N_("vista Cuadro / Disco") },
        { N_("L / Mayús+L"), N_("buscar el limbo en el cuadro / en todos") },
        { "M", N_("modo marcar: clic umbra, Mayús+clic poro, clic derecho borra") },
        { "G", N_("el próximo clic empieza un grupo nuevo") }, { "U", N_("unir el grupo elegido con otro") },
        { "R", N_("renumerar los grupos de izquierda a derecha") }, { N_("X / Supr"), N_("borrar la mancha seleccionada") },
        { "C", N_("sellar (cerrar) la observación") }, { "A", N_("agregar una nota") },
        { "+ / − / 0", N_("acercar / alejar / encuadrar; la rueda también acerca") },
        { N_("Esc"), N_("salir del modo marcar") }, { "F11", N_("pantalla completa") }, { "Ctrl+Q", N_("salir") },
    };
    GString *s = g_string_new("");
    for (size_t i = 0; i < sizeof K / sizeof *K; i++)
        g_string_append_printf(s, "<tt><b>%-16s</b></tt> %s\n", _(K[i][0]), _(K[i][1]));
    GtkWidget *d = gtk_message_dialog_new(GTK_WINDOW(a->win), GTK_DIALOG_MODAL, GTK_MESSAGE_INFO, GTK_BUTTONS_CLOSE, NULL);
    gtk_window_set_title(GTK_WINDOW(d), _("Teclas"));
    gtk_message_dialog_set_markup(GTK_MESSAGE_DIALOG(d), s->str);
    gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
    g_string_free(s, TRUE);
}

/* La guía de uso: docs/ayuda/<idioma>.txt, metida en el programa por tools/make_help.sh. */
#include "help_text.h"
void hg_help_dialog(App *a) { help_show(GTK_WINDOW(a->win), HELP_DOCS); }

void hg_about_dialog(App *a)
{
    const AboutText t = { "heliographia", "Heliographia", HG_VERSION,
        "Solar observing: Wolf number, heliographic mapping of sunspots and rotation",
        _("Manchas solares y número de Wolf: sesiones de varias imágenes ubicadas sobre el disco, conteo de "
                 "manchas y grupos, tarjetas selladas compatibles con Wolf Counter.\n"
                 "\n"
                 "Núcleo FITS de Photometria; efeméride solar según J. Meeus, Astronomical Algorithms (caps. 25 y 29).") };
    about_show(GTK_WINDOW(a->win), &t, NULL, NULL, NULL);
}

/* ---------- ocupado: avance y cancelación ---------- */

struct HgBusy {
    GtkWidget *win, *label, *bar;
    int cancel;
    gint64 last;
};

static void busy_cancel(GtkWidget *w, HgBusy *b)
{
    (void)w;
    b->cancel = 1;
    gtk_label_set_text(GTK_LABEL(b->label), _("Cancelando…"));
}

static gboolean busy_delete(GtkWidget *w, GdkEvent *e, HgBusy *b)
{
    (void)w; (void)e;
    b->cancel = 1;
    return TRUE;   /* no se cierra hasta que termine */
}

HgBusy *hg_busy_new(App *a, const char *title)
{
    HgBusy *b = g_new0(HgBusy, 1);
    b->win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(b->win), title);
    gtk_window_set_transient_for(GTK_WINDOW(b->win), GTK_WINDOW(a->win));
    gtk_window_set_modal(GTK_WINDOW(b->win), TRUE);
    gtk_window_set_position(GTK_WINDOW(b->win), GTK_WIN_POS_CENTER_ON_PARENT);
    gtk_window_set_default_size(GTK_WINDOW(b->win), 420, -1);
    g_signal_connect(b->win, "delete-event", G_CALLBACK(busy_delete), b);
    GtkWidget *vb = gtk_vbox_new(FALSE, 6);
    gtk_container_set_border_width(GTK_CONTAINER(vb), 10);
    b->label = gtk_label_new(title);
    gtk_misc_set_alignment(GTK_MISC(b->label), 0, 0.5);
    b->bar = gtk_progress_bar_new();
    GtkWidget *bb = gtk_hbutton_box_new();
    gtk_button_box_set_layout(GTK_BUTTON_BOX(bb), GTK_BUTTONBOX_END);
    GtkWidget *cancel = gtk_button_new_from_stock(GTK_STOCK_CANCEL);
    g_signal_connect(cancel, "clicked", G_CALLBACK(busy_cancel), b);
    gtk_container_add(GTK_CONTAINER(bb), cancel);
    gtk_box_pack_start(GTK_BOX(vb), b->label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vb), b->bar, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vb), bb, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(b->win), vb);
    gtk_widget_show_all(b->win);
    while (gtk_events_pending()) gtk_main_iteration_do(FALSE);
    return b;
}

int hg_busy_progress(int k, int n, const char *what, void *data)
{
    HgBusy *b = data;
    gint64 now = g_get_monotonic_time();
    if (now - b->last > 80000 || k >= n) {
        b->last = now;
        if (!b->cancel) gtk_label_set_text(GTK_LABEL(b->label), what);
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(b->bar), n > 0 ? fmin(1.0, (double)k / n) : 0);
        char t[48];
        snprintf(t, sizeof t, "%d / %d", k, n);
        gtk_progress_bar_set_text(GTK_PROGRESS_BAR(b->bar), t);
        while (gtk_events_pending()) gtk_main_iteration_do(FALSE);
    }
    return b->cancel;
}

int hg_busy_cancelled(const HgBusy *b)
{
    return b->cancel;
}

void hg_busy_free(HgBusy *b)
{
    if (!b) return;
    gtk_widget_destroy(b->win);
    g_free(b);
}

/* ---------- parámetros del apilado ---------- */

typedef struct {
    GtkWidget *ap, *ap_px;
    double scale;
} StackDlg;

static void stack_ap_changed(GtkWidget *w, StackDlg *d)
{
    (void)w;
    HgStackOpts o;
    hg_stack_opts_default(&o);
    o.ap_arcsec = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->ap));
    char t[96];
    if (d->scale > 0) snprintf(t, sizeof t, _("= %d px con este instrumento"), hg_stack_ap_px(&o, d->scale));
    else snprintf(t, sizeof t, _("escala desconocida: 200 px"));
    gtk_label_set_text(GTK_LABEL(d->ap_px), t);
}

int hg_stack_dialog(App *a, const char *video, double scale, HgStackOpts *o)
{
    GtkWidget *dlg = gtk_dialog_new_with_buttons(_("Apilar un video"), GTK_WINDOW(a->win), GTK_DIALOG_MODAL,
                                                 GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL, _("Apilar"), GTK_RESPONSE_OK,
                                                 NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
    GtkWidget *t = gtk_table_new(5, 3, FALSE);
    gtk_container_set_border_width(GTK_CONTAINER(t), 8);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), t, TRUE, TRUE, 0);
    const char *b = sas_last_sep(video);
    char *head = g_markup_printf_escaped("<b>%s</b>", b ? b + 1 : video);
    GtkWidget *hl = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(hl), head);
    g_free(head);
    gtk_misc_set_alignment(GTK_MISC(hl), 0, 0.5);
    gtk_table_attach(GTK_TABLE(t), hl, 0, 3, 0, 1, GTK_FILL, GTK_FILL, 4, 4);
    GtkWidget *keep = row(t, 1, _("Cuadros que se usan en cada zona (porcentaje, los mejores)"), spin(5, 100, 5, 0));
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(keep), o->keep_pct);
    StackDlg d = { NULL, NULL, scale };
    d.ap = row(t, 2, _("Punto de alineado (segundos de arco)"), spin(10, 300, 5, 0));
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d.ap), o->ap_arcsec);
    d.ap_px = gtk_label_new("");
    gtk_misc_set_alignment(GTK_MISC(d.ap_px), 0, 0.5);
    gtk_table_attach(GTK_TABLE(t), d.ap_px, 2, 3, 2, 3, GTK_FILL, GTK_FILL, 4, 2);
    g_signal_connect(d.ap, "value-changed", G_CALLBACK(stack_ap_changed), &d);
    stack_ap_changed(NULL, &d);
    GtkWidget *enh = row(t, 3, _("Versión realzada para ver (W)"), gtk_combo_box_new_text());
    gtk_combo_box_append_text(GTK_COMBO_BOX(enh), _("Ninguna"));
    gtk_combo_box_append_text(GTK_COMBO_BOX(enh), _("Prudente"));
    gtk_combo_box_append_text(GTK_COMBO_BOX(enh), _("Al límite (como Planetographia)"));
    gtk_combo_box_set_active(GTK_COMBO_BOX(enh), o->enhance < 0 ? 0 : o->enhance > 2 ? 2 : o->enhance);
    GtkWidget *note = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(note),
        _("<small>Apilado de superficie con puntos de alineado (motor de Planetographia): cada zona del disco se "
          "alinea por separado\ny toma sus mejores cuadros. 50″ es el tamaño de la zona donde el seeing es parejo. "
          "El limbo y el conteo\nse miden siempre sobre el apilado sin realzar: el realce deja anillos que pueden "
          "pasar por poros.</small>"));
    gtk_misc_set_alignment(GTK_MISC(note), 0, 0.5);
    gtk_table_attach(GTK_TABLE(t), note, 0, 3, 4, 5, GTK_FILL, GTK_FILL, 4, 6);
    gtk_widget_show_all(dlg);
    int ok = gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK;
    if (ok) {
        o->keep_pct = gtk_spin_button_get_value(GTK_SPIN_BUTTON(keep));
        o->ap_arcsec = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d.ap));
        o->enhance = gtk_combo_box_get_active(GTK_COMBO_BOX(enh));
    }
    gtk_widget_destroy(dlg);
    return ok;
}
