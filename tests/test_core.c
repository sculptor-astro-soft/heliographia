/* Heliographia — pruebas del núcleo (sin GTK).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "../core/ephem.h"
#include "../core/fits.h"
#include "../core/limb.h"
#include "../core/obs.h"
#include "../core/load.h"
#include "../core/solarstack.h"
#include "../core/video.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../core/sas_compat.h"

static int fails, checks;

#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FALLA %s:%d: ", __FILE__, __LINE__); \
    printf(__VA_ARGS__); printf("\n"); } } while (0)

static int near(double a, double b, double tol) { return fabs(a - b) <= tol; }

static void test_ephem(void)
{
    /* Meeus, ejemplo 29.a: 1992 oct 13, 0h TD. */
    HgSunEphem e;
    hg_sun_ephem(2448908.5, &e);
    CHECK(near(e.P, 26.27, 0.02), "P = %.3f (Meeus 26.27)", e.P);
    CHECK(near(e.B0, 5.99, 0.02), "B0 = %.3f (Meeus 5.99)", e.B0);
    CHECK(near(e.L0, 238.63, 0.03), "L0 = %.3f (Meeus 238.63)", e.L0);
    CHECK(e.carrington == 1861, "rotación %d (la 1861 empezó el 4 de octubre de 1992)", e.carrington);

    /* Semidiámetro cerca del perihelio y del afelio. */
    hg_sun_ephem(hg_jd(2026, 1, 3, 12, 0, 0), &e);
    CHECK(near(e.sd_arcsec, 975.5, 0.5), "SD perihelio %.2f", e.sd_arcsec);
    hg_sun_ephem(hg_jd(2026, 7, 4, 12, 0, 0), &e);
    CHECK(near(e.sd_arcsec, 943.9, 0.5), "SD afelio %.2f", e.sd_arcsec);

    /* Las rotaciones de Carrington avanzan de a una cada ~27.28 días y L0 baja. */
    HgSunEphem a, b;
    hg_sun_ephem(hg_jd(2026, 12, 1, 12, 0, 0), &a);
    hg_sun_ephem(hg_jd(2026, 12, 1, 12, 0, 0) + 27.2753, &b);
    CHECK(b.carrington == a.carrington + 1, "rotación %d → %d", a.carrington, b.carrington);
    CHECK(near(a.carr_frac + 1, b.carr_frac, 0.01), "rotación con decimales %.3f → %.3f", a.carr_frac, b.carr_frac);
    hg_sun_ephem(hg_jd(2026, 12, 1, 12, 0, 0) + 1, &b);
    double dl = a.L0 - b.L0;
    if (dl < 0) dl += 360;
    CHECK(near(dl, 13.2, 0.2), "L0 baja %.2f°/día", dl);

    double jd;
    CHECK(hg_parse_iso("2026-12-01T13:45:30", &jd), "parse");
    char s[40];
    hg_fmt_iso(jd, s, sizeof s, 'T');
    CHECK(!strcmp(s, "2026-12-01T13:45:30Z"), "fmt %s", s);
    CHECK(hg_parse_iso("2026-12-01 13:45", &jd), "parse con espacio");
    CHECK(!hg_parse_iso("2026-13-01", &jd), "mes 13 rechazado");
}

/* Cuadro sintético: disco con oscurecimiento al limbo y dos manchas, centro
 * fuera del cuadro (se ve solo un arco), con supermuestreo en el borde. */
static PmImage *synth(int w, int h, double cx, double cy, double R, unsigned seed)
{
    PmImage *img = pm_image_new(w, h, 1);
    srand(seed);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            double acc = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    double px = x + (sx + 0.5) / 4 - 0.5, py = y + (sy + 0.5) / 4 - 0.5;
                    double d = hypot(px - cx, py - cy);
                    double v = 80;
                    if (d < R) {
                        double mu = sqrt(1 - (d / R) * (d / R));
                        v = 80 + 3000 * (1 - 0.6 * (1 - mu));
                        if (hypot(px - (cx + 0.92 * R), py - cy) < 18) v *= 0.3;   /* mancha cerca del limbo */
                        if (hypot(px - 900, py - 600) < 25) v *= 0.25;
                    }
                    acc += v;
                }
            img->data[(size_t)y * w + x] = (float)(acc / 16 + (rand() % 41 - 20));
        }
    return img;
}

static void test_limb(void)
{
    double cx = -380.3, cy = 512.7, R = 1300;
    PmImage *img = synth(1200, 900, cx, cy, R, 7);
    HgLimbFit f;
    CHECK(hg_limb_fit(img, R, &f), "ajuste radio fijo: %s", f.msg);
    CHECK(near(f.cx, cx, 0.6) && near(f.cy, cy, 0.6), "centro fijo (%.2f, %.2f) vs (%.2f, %.2f)", f.cx, f.cy, cx, cy);
    CHECK(f.rms < 0.6, "rms %.3f", f.rms);
    CHECK(f.span_deg > 30 && f.span_deg < 60, "arco %.1f°", f.span_deg);
    CHECK(hg_limb_fit(img, 0, &f), "ajuste radio libre: %s", f.msg);
    CHECK(near(f.r, R, 3), "radio libre %.2f vs %.2f", f.r, R);
    pm_image_free(img);

    /* Disco entero (afocal): el radio libre sale preciso. */
    img = synth(800, 700, 410.2, 345.9, 280, 3);
    CHECK(hg_limb_fit(img, 0, &f), "disco entero: %s", f.msg);
    CHECK(near(f.r, 280, 0.5) && near(f.cx, 410.2, 0.5), "disco entero r %.2f cx %.2f", f.r, f.cx);
    CHECK(f.span_deg > 350, "arco completo %.1f", f.span_deg);
    pm_image_free(img);

    /* Cuadro todo adentro del disco: no hay limbo y las manchas no lo engañan. */
    img = synth(600, 400, 300, 200, 5000, 5);
    CHECK(!hg_limb_fit(img, 5000, &f), "encontró limbo donde no hay (%.1f, %.1f)", f.cx, f.cy);
    pm_image_free(img);
}

/* Luz blanca con luz difusa, como el video del usuario (SharpCap, ~25/255 de cielo): cielo con una
 * aureola que cae al alejarse del limbo, oscurecimiento al limbo fuerte (u = 0.8), seeing de ~3 px y
 * una mancha grande cerca del borde. Valores en 0–255. */
static PmImage *synth_white(int w, int h, double cx, double cy, double R, double sky, unsigned seed, int umbra_edge)
{
    PmImage *img = pm_image_new(w, h, 1);
    srand(seed);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            double acc = 0;
            for (int sy = -1; sy <= 1; sy++)
                for (int sx = -1; sx <= 1; sx++) {
                    double px = x + 1.5 * sx, py = y + 1.5 * sy;   /* desenfoque de seeing */
                    double d = hypot(px - cx, py - cy), v;
                    if (d < R) {
                        double mu = sqrt(1 - (d / R) * (d / R));
                        v = sky + 205 * (1 - 0.8 * (1 - mu));
                        if (hypot(px - (cx + 0.6 * R), py - cy) < 30) v *= 0.3;
                        if (umbra_edge && hypot(px - 0, py - h / 2.0) < 70) v = sky + 0.25 * (v - sky);
                    } else v = sky + 30 * exp(-(d - R) / 40.0);      /* aureola */
                    acc += v;
                }
            img->data[(size_t)y * w + x] = (float)(acc / 9 + (rand() % 7 - 3));
        }
    return img;
}

static void test_limb_white(void)
{
    double cx = -2600.4, cy = 455.2, R = 3900;
    PmImage *img = synth_white(1400, 1000, cx, cy, R, 25, 11, 0);
    HgLimbFit f;
    CHECK(hg_limb_fit(img, R, &f), "luz blanca con luz difusa, radio fijo: %s", f.msg);
    CHECK(near(f.cx, cx, 1.5) && near(f.cy, cy, 1.5), "centro (%.2f, %.2f) vs (%.2f, %.2f)", f.cx, f.cy, cx, cy);
    CHECK(f.rms < 1.0, "rms %.2f", f.rms);
    pm_image_free(img);

    /* Más luz difusa todavía: cielo en 50/255. */
    img = synth_white(1400, 1000, cx, cy, R, 50, 12, 0);
    CHECK(hg_limb_fit(img, R, &f), "cielo en 50: %s", f.msg);
    CHECK(near(f.cx, cx, 2) && near(f.cy, cy, 2), "cielo en 50: centro (%.2f, %.2f)", f.cx, f.cy);
    pm_image_free(img);

    /* Todo adentro del disco con una umbra que toca el borde: no es limbo. */
    img = synth_white(1400, 1000, 700, 500, 5000, 25, 13, 1);
    CHECK(!hg_limb_fit(img, 5000, &f), "una umbra en el borde pasó por limbo (%.1f, %.1f)", f.cx, f.cy);
    pm_image_free(img);
}

static void test_obs(void)
{
    char tmp[700], dir[760];
    snprintf(dir, sizeof dir, "%s/hgtestXXXXXX", sas_tmp_dir(tmp, sizeof tmp));
    CHECK(mkdtemp(dir) != NULL, "mkdtemp");
    hg_set_data_dir(dir);

    HgInstruments L = { 0 };
    HgInstrument in;
    hg_instrument_default(&in);
    snprintf(in.name, sizeof in.name, "Refractor 80 f/15 + SV205 \"AstroSolar\"");
    hg_instrument_make_id(&L, in.name, in.id, sizeof in.id);
    CHECK(!strcmp(in.id, "refractor-80-f-15-sv205-astrosolar"), "id %s", in.id);
    in.focal_mm = 1200; in.pixel_um = 1.45; in.k = 0.8; in.sensor_w = 3264; in.sensor_h = 2448;
    hg_instruments_add(&L, &in);
    char ip[1200];
    snprintf(ip, sizeof ip, "%s/instruments.json", dir);
    CHECK(hg_instruments_save(ip, &L) == 0, "guardar instrumentos");
    hg_instruments_free(&L);
    CHECK(hg_instruments_load(ip, &L) == 1, "leer instrumentos");
    CHECK(!strcmp(L.v[0].name, in.name) && L.v[0].k == 0.8, "instrumento leído");
    CHECK(near(hg_instrument_scale(&L.v[0]), 0.2492, 0.0005), "escala %.4f", hg_instrument_scale(&L.v[0]));

    HgObs *o = hg_obs_new(dir, hg_jd(2026, 12, 1, 13, 45, 0), &L.v[0], "Observador");
    CHECK(near(hg_obs_radius_px(o), 3906, 10), "radio %.1f px", hg_obs_radius_px(o));
    char err[256];
    CHECK(hg_obs_add_frame(o, "/x/a.fits", 3264, 2448, 0, 1200, 1.45, err, sizeof err) == 0, "cuadro: %s", err);
    CHECK(hg_obs_add_frame(o, "/x/b.png", 1920, 1080, 0, 0, 0, err, sizeof err) < 0, "otro sensor aceptado");
    CHECK(hg_obs_add_frame(o, "/x/c.fits", 3264, 2448, 0, 600, 0, err, sizeof err) < 0, "otra focal aceptada");
    CHECK(hg_obs_add_frame(o, "/x/a.fits", 3264, 2448, 0, 0, 0, err, sizeof err) < 0, "cuadro repetido aceptado");

    int g1 = hg_obs_new_group(o);
    hg_obs_add_spot(o, 0, 0.30, 0.10, HG_SPOT_UMBRA, g1);
    hg_obs_add_spot(o, 0, 0.31, 0.11, HG_SPOT_UMBRA, g1);
    hg_obs_add_spot(o, 0, 0.32, 0.10, HG_SPOT_PORE, g1);
    hg_obs_add_spot(o, 0, 0.33, 0.12, HG_SPOT_PENUMBRA, g1);
    int s4 = hg_obs_add_spot(o, 0, -0.5, -0.2, HG_SPOT_UMBRA, 0);   /* grupo nuevo */
    int g, f;
    hg_obs_count(o, &g, &f);
    CHECK(g == 2 && f == 4, "g %d f %d", g, f);
    CHECK(near(hg_obs_r(o), 0.8 * 24, 1e-9), "R %.2f", hg_obs_r(o));
    CHECK(hg_obs_spot_near(o, 0.301, 0.101, 0.005) > 0, "mancha cercana");
    hg_obs_tidy_groups(o);
    CHECK(hg_obs_group(o, hg_obs_spot(o, s4)->group)->number == 1, "numeración de izquierda a derecha");
    snprintf(o->note, sizeof o->note, "Seeing \"malo\"\ncon nubes");
    CHECK(hg_obs_save(o, err, sizeof err) == 0, "guardar: %s", err);

    HgObs *p = hg_obs_load(o->dir, err, sizeof err);
    CHECK(p != NULL, "leer: %s", err);
    if (p) {
        hg_obs_count(p, &g, &f);
        CHECK(g == 2 && f == 4 && p->nframes == 1, "leído g %d f %d cuadros %d", g, f, p->nframes);
        CHECK(!strcmp(p->note, o->note), "nota");
        CHECK(near(p->jd, o->jd, 1e-5), "fecha");
        CHECK(p->instr.focal_mm == 1200, "instrumento copiado");
        CHECK(p->next_id == o->next_id, "next_id");

        CHECK(hg_obs_seal(p), "sellar");
        CHECK(hg_obs_add_spot(p, 0, 0, 0, HG_SPOT_UMBRA, 0) < 0, "mancha agregada a una sellada");
        p->instr.k = 2.0;   /* cambia la k del instrumento: la sellada guarda la suya */
        CHECK(near(hg_obs_r(p), 19.2, 1e-9), "R sellado %.2f", hg_obs_r(p));
        CHECK(hg_obs_add_note(p, "Revisado con HMI") == 0 && p->nnotes == 1, "nota después del sello");
        CHECK(hg_obs_save(p, err, sizeof err) == 0, "guardar sellada");
        HgObs *q = hg_obs_load(p->dir, err, sizeof err);
        CHECK(q && q->sealed && q->nnotes == 1 && !strcmp(q->notes_after[0].text, "Revisado con HMI"), "sello leído");
        hg_obs_free(q);
        hg_obs_free(p);
    }
    int n;
    char **list = hg_obs_list(dir, &n);
    CHECK(n == 1, "lista %d", n);
    hg_strv_free(list, n);
    hg_obs_free(o);
    hg_instruments_free(&L);
    if (sas_rmtree(dir) != 0) printf("no se pudo borrar %s\n", dir);
}

/* Un video corto (fila 0 arriba, como los videos): el limbo arriba a la izquierda, una mancha, y en cada
 * cuadro un corrimiento y un desenfoque distintos. */
static double sun_px(double x, double y)
{
    double d = hypot(x + 250, y + 120), R = 520;
    if (d > R) return 12;
    double mu = sqrt(1 - (d / R) * (d / R)), v = 12 + 200 * (1 - 0.6 * (1 - mu));
    double s = hypot(x - 230, y - 170);
    if (s < 7) v *= 0.3;
    else if (s < 16) v *= 0.75;
    return v;
}

static void test_stack(void)
{
    char tmp[200], dir[260], ser[300], out[300], enh[300], noise[300], msg[256];
    snprintf(dir, sizeof dir, "%s/hgstkXXXXXX", sas_tmp_dir(tmp, sizeof tmp));
    CHECK(mkdtemp(dir) != NULL, "mkdtemp");
    snprintf(ser, sizeof ser, "%s/sol.ser", dir);
    snprintf(out, sizeof out, "%s/st.fits", dir);
    snprintf(enh, sizeof enh, "%s/st-realce.fits", dir);
    snprintf(noise, sizeof noise, "%s/st-ruido.fits", dir);
    const int W = 360, H = 280, N = 24;
    PgSerWriter *w = pg_ser_create(ser, W, H, PG_CFA_MONO, 8, "", "", "", msg, sizeof msg);
    CHECK(w != NULL, "SER: %s", msg);
    if (!w) return;
    float *f = malloc(sizeof(float) * W * H);
    srand(9);
    for (int k = 0; k < N; k++) {
        double gx = (rand() % 600 - 300) / 100.0, gy = (rand() % 600 - 300) / 100.0, b = 0.4 + (rand() % 100) / 60.0;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                double a = 0;
                for (int t = -1; t <= 1; t++)
                    for (int u = -1; u <= 1; u++) a += sun_px(x + gx + t * b, y + gy + u * b);
                f[y * W + x] = (float)(a / 9 + (rand() % 7 - 3));
            }
        pg_ser_add(w, f, 2461011.0 + k / 86400.0);
    }
    free(f);
    CHECK(pg_ser_finish(w) == 0, "SER cerrado");

    HgStackOpts o;
    hg_stack_opts_default(&o);
    CHECK(hg_stack_ap_px(&o, 0.2492) == 200, "50″ a 0.2492″/px: %d px", hg_stack_ap_px(&o, 0.2492));
    CHECK(hg_stack_ap_px(&o, 1.6) == 30, "50″ a 1.6″/px (celular afocal): %d px", hg_stack_ap_px(&o, 1.6));
    CHECK(hg_stack_ap_px(&o, 0) == 200, "sin escala: 200 px");
    o.ap_px = 64;
    HgStackInfo in;
    int r = hg_stack_video(ser, &o, 0, 0, out, noise, enh, &in, NULL, NULL, msg, sizeof msg);
    CHECK(r == 0, "apilado: %s", msg);
    if (r == 0) {
        CHECK(in.used > 0 && in.used <= N && in.total == N, "usados %d de %d", in.used, in.total);
        CHECK(in.w <= W && in.h <= H && in.w > W - 40 && in.h > H - 40, "tamaño %dx%d", in.w, in.h);
        CHECK(in.video_w == W && in.video_h == H, "tamaño del video");
        CHECK(near(in.jd, 2461011.0 + (N - 1) / 2.0 / 86400.0, 30 / 86400.0), "fecha a la mitad de los usados");
        PmImage *img = NULL;
        CHECK(pm_load(out, &img, msg, sizeof msg) == 0, "leer el apilado: %s", msg);
        HgLimbFit lf;
        if (img) {
            CHECK(hg_limb_fit(img, 520, &lf), "limbo en el apilado: %s", lf.msg);
            /* En el video el centro está arriba (y = −120); en la convención de Heliographia, fila 0 abajo,
             * queda por encima del borde superior: y > alto. */
            CHECK(lf.cy > img->h + 50 && lf.cx < -200, "orientación: centro (%.1f, %.1f), alto %d", lf.cx, lf.cy, img->h);
            CHECK(lf.rms < 1.0, "rms del limbo en el apilado %.2f", lf.rms);
            pm_image_free(img);
        }
        CHECK(sas_stat(enh, &(struct stat){0}) == 0 && sas_stat(noise, &(struct stat){0}) == 0, "realce y ruido guardados");

        HgInstruments L = { 0 };
        HgInstrument ins;
        hg_instrument_default(&ins);
        snprintf(ins.id, sizeof ins.id, "x");
        ins.sensor_w = W; ins.sensor_h = H;
        HgObs *ob = hg_obs_new(dir, 2461011.0, &ins, "P");
        HgFrame src;
        memset(&src, 0, sizeof src);
        src.stack_used = in.used; src.stack_total = in.total; src.video_w = W; src.video_h = H; src.stack_ap = 64;
        snprintf(src.stack_video, sizeof src.stack_video, "%s", ser);
        char err[256];
        CHECK(hg_obs_add_stacked(ob, out, in.w, in.h, in.jd, &src, 0, 0, err, sizeof err) == 0,
              "apilado de un video del sensor: %s", err);
        CHECK(hg_obs_add_frame(ob, "/x/otro.fits", W, H, 0, 0, 0, err, sizeof err) == 1, "cuadro suelto del mismo sensor: %s", err);
        src.video_w = W / 2;
        CHECK(hg_obs_add_stacked(ob, "/x/b.fits", 100, 100, 0, &src, 0, 0, err, sizeof err) < 0, "video de otro sensor aceptado");
        CHECK(hg_obs_save(ob, err, sizeof err) == 0, "guardar: %s", err);
        HgObs *re = hg_obs_load(ob->dir, err, sizeof err);
        CHECK(re && re->frames[0].stack_used == in.used && re->frames[0].video_w == W && re->frames[0].stack_ap == 64,
              "datos del apilado leídos");
        hg_obs_free(re);
        hg_obs_free(ob);
        hg_instruments_free(&L);
    }
    if (sas_rmtree(dir) != 0) printf("no se pudo borrar %s\n", dir);
}

int main(void)
{
    test_ephem();
    test_limb();
    test_limb_white();
    test_obs();
    test_stack();
    printf("%d comprobaciones, %d fallas\n", checks, fails);
    return fails != 0;
}
