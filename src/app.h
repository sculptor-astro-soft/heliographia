/* Heliographia — ventana principal.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#ifndef HG_APP_H
#define HG_APP_H

#include <gtk/gtk.h>
#include "../core/obs.h"
#include "../core/stretch.h"
#include "../core/solarstack.h"

enum { VIEW_FRAME = 0, VIEW_DISK = 1 };
enum { GROUP_BY_DATE = 0, GROUP_BY_INSTRUMENT, GROUP_BY_BAND, GROUP_BY_CARRINGTON };

typedef struct {
    GtkWidget *win, *notebook, *paned_l, *paned_r;
    GtkWidget *cards_view, *frames_view, *group_combo;
    GtkTreeStore *cards;
    GtkListStore *frames;
    GtkWidget *area;
    GtkWidget *title_label, *limb_label, *fixed_check, *calib_btn, *preset_combo;
    GtkWidget *groups_view, *totals_label, *seal_label, *info_label, *mode_label;
    GtkListStore *groups;
    GtkWidget *mark_btn;    /* botón Marcar de la barra */

    HgInstruments instr;
    HgObs *obs;
    int    cur;             /* cuadro actual, −1 ninguno */
    PmImage *img;           /* cuadro actual en memoria (uno solo por vez): el limbo y las medidas, siempre sobre este */
    PmImage *disp;          /* lo que se ve, si no es img: la versión realzada de un apilado (W) */
    int    show_enh;        /* ver los apilados realzados */
    double stack_keep, stack_ap;   /* últimos parámetros del apilado (mejor %, punto de alineado en ″) */
    PmLut  lut;
    int    preset;
    int    view;
    double zoom, x0, y0;    /* vista del cuadro (PmView) */
    int    fit;             /* 1: encuadre automático */
    int    mark;            /* modo marcar manchas */
    int    active_group;
    int    selected_spot;
    int    group_by;
    double last_scale;      /* escala medida con el último ajuste libre */
    gboolean dragging, moving_frame;
    double drag_x, drag_y;
    char   observer[96];
    int    classic_theme;
    int    filling;         /* cargando listas: no reaccionar a la selección */
} App;

/* dialogs.c */
void hg_instruments_dialog(App *a);
int  hg_new_obs_dialog(App *a);          /* 1 si se creó y abrió */
void hg_keys_dialog(App *a);
void hg_help_dialog(App *a);
void hg_about_dialog(App *a);
void hg_note_dialog(App *a);
void hg_message(App *a, GtkMessageType t, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
int  hg_confirm(App *a, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void hg_instruments_store(App *a);

/* Ocupado: una ventanita con la barra de avance y «Cancelar» (para los apilados). */
typedef struct HgBusy HgBusy;
HgBusy *hg_busy_new(App *a, const char *title);
int     hg_busy_progress(int k, int n, const char *what, void *busy);   /* PgProgress: distinto de 0 si se canceló */
int     hg_busy_cancelled(const HgBusy *b);
void    hg_busy_free(HgBusy *b);
/* Parámetros del apilado de un video; 1 si se aceptó. scale: ″/px del instrumento (0 si no se sabe). */
int     hg_stack_dialog(App *a, const char *video, double scale, HgStackOpts *o);

/* app.c */
void app_open_obs(App *a, const char *dir);
void app_refresh_cards(App *a);
void app_changed(App *a);               /* guarda y actualiza todo */
void app_config_save(App *a);

#endif
