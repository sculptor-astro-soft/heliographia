/* Heliographia — íconos de la barra, dibujados con Cairo en 24×24 según el
 * criterio común de la familia (sculptor_icons.h).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "hg_icons.h"
#include "sculptor_icons.h"

#include <math.h>

#define INK 0.1, 0.1, 0.15

static void disk(cairo_t *cr, double x, double y, double r)
{
    cairo_new_path(cr);
    cairo_arc(cr, x, y, r, 0, 2 * M_PI);
}

/* El Sol con oscurecimiento al limbo. */
static void sun(cairo_t *cr, double cx, double cy, double r)
{
    cairo_pattern_t *g = cairo_pattern_create_radial(cx, cy, 0, cx, cy, r);
    cairo_pattern_add_color_stop_rgb(g, 0, 1, 0.93, 0.62);
    cairo_pattern_add_color_stop_rgb(g, 0.75, 0.98, 0.78, 0.35);
    cairo_pattern_add_color_stop_rgb(g, 1, 0.88, 0.55, 0.18);
    disk(cr, cx, cy, r);
    cairo_set_source(cr, g);
    cairo_fill(cr);
    cairo_pattern_destroy(g);
}

/* Una mancha: penumbra y umbra. */
static void spot(cairo_t *cr, double x, double y, double r)
{
    disk(cr, x, y, r);
    cairo_set_source_rgb(cr, 0.55, 0.35, 0.18);
    cairo_fill(cr);
    disk(cr, x, y, r * 0.5);
    cairo_set_source_rgb(cr, 0.15, 0.08, 0.04);
    cairo_fill(cr);
}

/* Cuadro: un trozo del disco dentro del marco de la cámara. */
static void icon_frame(cairo_t *cr)
{
    cairo_save(cr);
    cairo_rectangle(cr, 2, 4, 20, 16);
    cairo_clip(cr);
    sun(cr, 20, 22, 17);
    spot(cr, 10, 13, 2.6);
    spot(cr, 14, 10, 1.4);
    cairo_restore(cr);
    cairo_set_source_rgb(cr, INK);
    cairo_set_line_width(cr, 1.2);
    cairo_rectangle(cr, 2.5, 4.5, 19, 15);
    cairo_stroke(cr);
}

/* Disco con la grilla heliográfica. */
static void icon_disk(cairo_t *cr)
{
    sun(cr, 12, 12, 10);
    cairo_set_source_rgba(cr, 0.45, 0.25, 0.05, 0.8);
    cairo_set_line_width(cr, 0.8);
    for (int i = -1; i <= 1; i++) {
        double y = 12 + i * 5, h = sqrt(100 - 25.0 * i * i);
        cairo_move_to(cr, 12 - h, y); cairo_line_to(cr, 12 + h, y);
    }
    cairo_stroke(cr);
    cairo_save(cr);
    cairo_translate(cr, 12, 12);
    cairo_scale(cr, 0.5, 1);
    disk(cr, 0, 0, 10);
    cairo_restore(cr);
    cairo_stroke(cr);
    cairo_move_to(cr, 12, 2); cairo_line_to(cr, 12, 22);
    cairo_stroke(cr);
    spot(cr, 7.5, 9, 1.6);
    spot(cr, 15, 14.5, 1.3);
}

/* Limbo: arco del disco y la circunferencia verde ajustada. */
static void icon_limb(cairo_t *cr)
{
    cairo_set_source_rgb(cr, 0.95, 0.7, 0.3);
    cairo_set_line_width(cr, 3);
    cairo_new_path(cr);
    cairo_arc(cr, 12, 12, 8, M_PI * 0.6, M_PI * 1.6);
    cairo_stroke(cr);
    cairo_set_source_rgb(cr, 0.1, 0.55, 0.2);
    cairo_set_line_width(cr, 1.4);
    double dsh[2] = { 2.2, 1.6 };
    cairo_set_dash(cr, dsh, 2, 0);
    disk(cr, 12, 12, 9.5);
    cairo_stroke(cr);
    cairo_set_dash(cr, NULL, 0, 0);
    cairo_set_source_rgb(cr, INK);
    cairo_set_line_width(cr, 1.2);
    cairo_move_to(cr, 10, 12); cairo_line_to(cr, 14, 12);
    cairo_move_to(cr, 12, 10); cairo_line_to(cr, 12, 14);
    cairo_stroke(cr);
}

/* Limbo en todos: tres cuadros con su circunferencia. */
static void icon_limb_all(cairo_t *cr)
{
    for (int i = 2; i >= 0; i--) {
        double o = i * 3;
        cairo_set_source_rgb(cr, 0.97, 0.97, 0.95);
        cairo_rectangle(cr, 1.5 + o, 1.5 + o, 15, 15);
        cairo_fill_preserve(cr);
        cairo_set_source_rgb(cr, 0.45, 0.45, 0.5);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
        cairo_set_source_rgb(cr, 0.1, 0.55, 0.2);
        cairo_set_line_width(cr, 1.3);
        disk(cr, 9 + o, 9 + o, 5);
        cairo_stroke(cr);
    }
}

/* Marcar manchas: la mancha con la retícula naranja. */
static void icon_mark(cairo_t *cr)
{
    spot(cr, 12, 12, 5);
    cairo_set_source_rgb(cr, 0.95, 0.5, 0.1);
    cairo_set_line_width(cr, 1.5);
    cairo_move_to(cr, 12, 1); cairo_line_to(cr, 12, 5.5);
    cairo_move_to(cr, 12, 18.5); cairo_line_to(cr, 12, 23);
    cairo_move_to(cr, 1, 12); cairo_line_to(cr, 5.5, 12);
    cairo_move_to(cr, 18.5, 12); cairo_line_to(cr, 23, 12);
    cairo_stroke(cr);
}

/* Grupo nuevo: manchas dentro de un recuadro de trazos, con un más. */
static void icon_group(cairo_t *cr)
{
    spot(cr, 7, 10, 2.4);
    spot(cr, 12, 12, 1.6);
    spot(cr, 9, 15, 1.2);
    cairo_set_source_rgb(cr, 0.2, 0.4, 0.9);
    cairo_set_line_width(cr, 1.2);
    double dsh[2] = { 2, 1.5 };
    cairo_set_dash(cr, dsh, 2, 0);
    cairo_rectangle(cr, 2.5, 5.5, 13, 13);
    cairo_stroke(cr);
    cairo_set_dash(cr, NULL, 0, 0);
    cairo_set_source_rgb(cr, 0.1, 0.55, 0.2);
    cairo_set_line_width(cr, 2.2);
    cairo_move_to(cr, 19.5, 2); cairo_line_to(cr, 19.5, 9);
    cairo_move_to(cr, 16, 5.5); cairo_line_to(cr, 23, 5.5);
    cairo_stroke(cr);
}

/* Unir grupos: dos recuadros que se juntan en uno. */
static void icon_merge(cairo_t *cr)
{
    spot(cr, 6, 8, 1.8);
    spot(cr, 17, 16, 1.8);
    cairo_set_source_rgb(cr, 0.2, 0.4, 0.9);
    cairo_set_line_width(cr, 1.2);
    double dsh[2] = { 2, 1.5 };
    cairo_set_dash(cr, dsh, 2, 0);
    cairo_rectangle(cr, 1.5, 3.5, 9, 9);
    cairo_rectangle(cr, 12.5, 11.5, 9, 9);
    cairo_stroke(cr);
    cairo_set_dash(cr, NULL, 0, 0);
    cairo_set_source_rgb(cr, INK);
    cairo_set_line_width(cr, 1.4);
    cairo_move_to(cr, 9, 11); cairo_line_to(cr, 14, 14);
    cairo_stroke(cr);
    cairo_move_to(cr, 14.5, 14.3); cairo_line_to(cr, 10.8, 14.5); cairo_line_to(cr, 12.8, 11.3); cairo_close_path(cr);
    cairo_fill(cr);
}

/* Borrar la mancha: la mancha tachada. */
static void icon_delete(cairo_t *cr)
{
    spot(cr, 11, 11, 5);
    cairo_set_source_rgb(cr, 0.8, 0.1, 0.1);
    cairo_set_line_width(cr, 2.2);
    cairo_move_to(cr, 14, 14); cairo_line_to(cr, 22, 22);
    cairo_move_to(cr, 22, 14); cairo_line_to(cr, 14, 22);
    cairo_stroke(cr);
}

/* Nota: una hoja con renglones. */
static void icon_note(cairo_t *cr)
{
    cairo_set_source_rgb(cr, 0.97, 0.97, 0.9);
    cairo_rectangle(cr, 4.5, 2.5, 15, 19);
    cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, 0.3, 0.3, 0.35);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
    cairo_set_source_rgb(cr, 0.2, 0.2, 0.25);
    for (int i = 0; i < 5; i++) { cairo_move_to(cr, 7, 7 + i * 3); cairo_line_to(cr, i == 4 ? 12 : 17, 7 + i * 3); }
    cairo_stroke(cr);
}

/* Sellar: el sello de lacre rojo. */
static void icon_seal(cairo_t *cr)
{
    for (int i = 0; i < 10; i++) {
        double a = i * 2 * M_PI / 10;
        disk(cr, 12 + 7.5 * cos(a), 13 + 7.5 * sin(a), 2.4);
        cairo_set_source_rgb(cr, 0.7, 0.08, 0.08);
        cairo_fill(cr);
    }
    disk(cr, 12, 13, 8);
    cairo_set_source_rgb(cr, 0.75, 0.1, 0.1);
    cairo_fill(cr);
    disk(cr, 12, 13, 5);
    cairo_set_source_rgb(cr, 0.55, 0.05, 0.05);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
    sun(cr, 12, 13, 2.5);
}

void hg_icons_init(void)
{
    static const SculptorIcon I[] = {
        { "hg-frame", icon_frame }, { "hg-disk", icon_disk }, { "hg-limb", icon_limb }, { "hg-limb-all", icon_limb_all },
        { "hg-mark", icon_mark }, { "hg-group", icon_group }, { "hg-merge", icon_merge }, { "hg-delete", icon_delete },
        { "hg-note", icon_note }, { "hg-seal", icon_seal },
    };
    sculptor_icons_add(I, (int)G_N_ELEMENTS(I));
}
