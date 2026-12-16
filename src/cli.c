/* Heliographia — línea de comandos sin ventana.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "cli.h"
#include "frameimg.h"
#include "session.h"
#include "version.h"
#include "../core/ephem.h"
#include "i18n.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "../core/sas_compat.h"

static void usage(FILE *f)
{
    fprintf(f,
        _("Heliographia %s — manchas solares y número de Wolf.\n\n"
        "Uso: heliographia [opciones]          (sin acciones abre la ventana)\n\n"
        "  --data DIR                  carpeta de datos (por defecto ~/.local/share/heliographia)\n"
        "  --ephem [FECHA]             P, B0, L0, semidiámetro y rotación de Carrington (UT)\n"
        "  --limb ARCHIVO              busca el limbo en una imagen\n"
        "        [--radius PX]         con el radio fijo (si no, radio libre)\n"
        "  --instruments               lista los instrumentos\n"
        "  --list                      lista las observaciones\n"
        "  --show OBS                  muestra una observación (id o carpeta)\n"
        "  --new --instrument ID [--date FECHA] [--observer NOMBRE] [--import ARCHIVOS…]\n"
        "                              crea una observación (fecha UT, por defecto ahora)\n"
        "  --obs OBS --import ARCHIVOS…  agrega cuadros a una observación\n"
        "  --free-radius               al importar, busca el limbo con radio libre\n"
        "  --video VIDEOS…             con --new u --obs: apila cada video (SER, AVI o una imagen de una\n"
        "                              secuencia) y lo agrega como un cuadro\n"
        "        [--keep PCT]          el mejor PCT %% de los cuadros en cada zona (50)\n"
        "        [--ap SEG]            lado del punto de alineado en segundos de arco (50)\n"
        "        [--no-enhance]        sin la versión realzada para ver\n"
        "        [--enhance-safe]      versión realzada con la pista prudente (por omisión, al límite)\n"
        "  --seal OBS                  sella (cierra) una observación\n"
        "  --version, --help\n\n"
        "FECHA: 2026-12-01T13:45:00 o \"2026-12-01 13:45\" (UT).\n"), HG_VERSION);
}

int hg_cli_wants(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--ephem") || !strcmp(a, "--limb") || !strcmp(a, "--instruments") || !strcmp(a, "--list") ||
            !strcmp(a, "--show") || !strcmp(a, "--new") || !strcmp(a, "--obs") || !strcmp(a, "--seal") ||
            !strcmp(a, "--version") || !strcmp(a, "--help") || !strcmp(a, "-h"))
            return 1;
    }
    return 0;
}

static void instruments_path(char *p, size_t n)
{
    snprintf(p, n, "%s/instruments.json", hg_data_dir());
}

static HgObs *open_obs(const char *ref)
{
    char dir[1200], err[256];
    struct stat st;
    if (sas_stat(ref, &st) == 0 && S_ISDIR(st.st_mode)) snprintf(dir, sizeof dir, "%s", ref);
    else snprintf(dir, sizeof dir, "%s/observations/%s", hg_data_dir(), ref);
    HgObs *o = hg_obs_load(dir, err, sizeof err);
    if (!o) fprintf(stderr, "heliographia: %s\n", err);
    return o;
}

static void print_obs(const HgObs *o)
{
    char d[40];
    int g, f;
    hg_fmt_iso(o->jd, d, sizeof d, ' ');
    hg_obs_count(o, &g, &f);
    printf(_("%s\n  fecha UT     %s\n  instrumento  %s (%s)\n  observador   %s\n"), o->id, d, o->instr.name,
           hg_band_name(o->instr.band), o->observer);
    printf(_("  cuadros      %d\n"), o->nframes);
    for (int i = 0; i < o->nframes; i++) {
        const HgFrame *fr = &o->frames[i];
        static const char *pl[] = { N_("sin ubicar"), N_("limbo"), N_("por manchas"), N_("a mano") };
        printf("    %2d  %-11s", i + 1, _(pl[fr->placement & 3]));
        if (fr->placement != HG_PLACE_NONE)
            printf(_(" centro (%.1f, %.1f) r %.1f"), fr->cx + 1, fr->cy + 1, fr->r);
        if (fr->placement == HG_PLACE_LIMB) printf(_(" rms %.2f arco %.0f°"), fr->rms, fr->span_deg);
        if (fr->stack_used > 0) printf(_(" apilado %d/%d"), fr->stack_used, fr->stack_total);
        const char *b = sas_last_sep(fr->path);
        printf("  %s\n", b ? b + 1 : fr->path);
    }
    if (hg_band_photosphere(o->instr.band))
        printf("  g %d  f %d  k %.3f%s  R %.1f\n", g, f, hg_obs_k(o), o->instr.k_provisional ? _(" (provisional)") : "",
               hg_obs_r(o));
    else
        printf(_("  g %d  f %d  (banda cromosférica: no da número de Wolf)\n"), g, f);
    if (o->sealed) { hg_fmt_iso(o->sealed_jd, d, sizeof d, ' '); printf(_("  sellada      %s UT\n"), d); }
    for (int i = 0; i < o->nnotes; i++) printf(_("  nota         %s\n"), o->notes_after[i].text);
}

static int cli_progress(int k, int n, const char *what, void *d)
{
    (void)d;
    static int last = -1;
    int pct = n ? 100 * k / n : 100;
    if (pct != last && (pct % 5 == 0 || k >= n)) {
        fprintf(stderr, "\r  %s %3d %%", what, pct);
        if (k >= n) fputc('\n', stderr);
        last = pct;
    }
    return 0;
}

static int do_videos(HgObs *o, char **files, int n, int fixed, const HgStackOpts *opts)
{
    int bad = 0;
    for (int i = 0; i < n; i++) {
        char err[256];
        HgLimbFit fit;
        HgStackInfo si;
        printf(_("  apilando %s\n"), files[i]);
        fflush(stdout);
        int idx = hg_import_video(o, files[i], opts, fixed, &fit, &si, cli_progress, NULL, err, sizeof err);
        if (idx < 0) { fprintf(stderr, _("  rechazado %s: %s\n"), files[i], err); bad++; continue; }
        printf(_("  %d de %d cuadros, puntos de %d px, %dx%d px, %.1f bits útiles\n"), si.used, si.total, si.ap_px, si.w,
               si.h, si.bits);
        if (fit.ok) printf(_("  limbo r %.1f rms %.2f arco %.0f°\n"), fit.r, fit.rms, fit.span_deg);
        else printf(_("  sin limbo (%s), queda para ubicar a mano\n"), fit.msg);
    }
    return bad;
}

static int do_import(HgObs *o, char **files, int n, int fixed)
{
    int bad = 0;
    for (int i = 0; i < n; i++) {
        char err[256];
        HgLimbFit fit;
        int idx = hg_import_file(o, files[i], fixed, &fit, err, sizeof err);
        if (idx < 0) { fprintf(stderr, _("  rechazado %s: %s\n"), files[i], err); bad++; continue; }
        if (fit.ok) printf(_("  %s: limbo r %.1f rms %.2f arco %.0f°%s%s\n"), files[i], fit.r, fit.rms, fit.span_deg,
                           fit.msg[0] ? " — " : "", fit.msg);
        else printf(_("  %s: sin limbo (%s), queda para ubicar a mano\n"), files[i], fit.msg);
    }
    return bad;
}

int hg_cli_run(int argc, char **argv)
{
    const char *date = NULL, *instr_id = NULL, *observer = NULL, *obs_ref = NULL, *limb = NULL, *show = NULL,
               *seal = NULL;
    double radius = 0;
    int ephem = 0, list = 0, instruments = 0, new_obs = 0, fixed = 1;
    char **files = NULL, **videos = NULL;
    int nfiles = 0, nvideos = 0;
    HgStackOpts sopts;
    hg_stack_opts_default(&sopts);
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        const char *next = i + 1 < argc ? argv[i + 1] : NULL;
        int has = next && strncmp(next, "--", 2) != 0;
        if (!strcmp(a, "--help") || !strcmp(a, "-h")) { usage(stdout); return 0; }
        else if (!strcmp(a, "--version")) { printf("heliographia %s\n", HG_VERSION); return 0; }
        else if (!strcmp(a, "--data") && has) { hg_set_data_dir(next); i++; }
        else if (!strcmp(a, "--ephem")) { ephem = 1; if (has) { date = next; i++; } }
        else if (!strcmp(a, "--date") && has) { date = next; i++; }
        else if (!strcmp(a, "--limb") && has) { limb = next; i++; }
        else if (!strcmp(a, "--radius") && has) { radius = atof(next); i++; }
        else if (!strcmp(a, "--instruments")) instruments = 1;
        else if (!strcmp(a, "--list")) list = 1;
        else if (!strcmp(a, "--show") && has) { show = next; i++; }
        else if (!strcmp(a, "--new")) new_obs = 1;
        else if (!strcmp(a, "--instrument") && has) { instr_id = next; i++; }
        else if (!strcmp(a, "--observer") && has) { observer = next; i++; }
        else if (!strcmp(a, "--obs") && has) { obs_ref = next; i++; }
        else if (!strcmp(a, "--seal") && has) { seal = next; i++; }
        else if (!strcmp(a, "--free-radius")) fixed = 0;
        else if (!strcmp(a, "--keep") && has) { sopts.keep_pct = atof(next); i++; }
        else if (!strcmp(a, "--ap") && has) { sopts.ap_arcsec = atof(next); i++; }
        else if (!strcmp(a, "--no-enhance")) sopts.enhance = 0;
        else if (!strcmp(a, "--enhance-safe")) sopts.enhance = 1;
        else if (!strcmp(a, "--video")) {
            videos = argv + i + 1;
            while (i + 1 < argc && strncmp(argv[i + 1], "--", 2) != 0) { i++; nvideos++; }
        } else if (!strcmp(a, "--import")) {
            files = argv + i + 1;
            while (i + 1 < argc && strncmp(argv[i + 1], "--", 2) != 0) { i++; nfiles++; }
        } else { fprintf(stderr, _("heliographia: opción desconocida %s\n\n"), a); usage(stderr); return 2; }
    }

    double jd = hg_jd_now();
    if (date && !hg_parse_iso(date, &jd)) { fprintf(stderr, _("heliographia: fecha inválida: %s\n"), date); return 2; }

    if (ephem) {
        HgSunEphem e;
        char d[40];
        hg_sun_ephem(jd, &e);
        hg_fmt_iso(jd, d, sizeof d, 'T');
        printf(_("Fecha UT        %s\nP               %+.2f°\nB0              %+.2f°\nL0              %.2f°\n"
               "Semidiámetro    %.2f″  (distancia %.6f UA)\nRotación        %d  (%.3f)\n"),
               d, e.P, e.B0, e.L0, e.sd_arcsec, e.r_au, e.carrington, e.carr_frac);
    }

    if (limb) {
        PmImage *img;
        HgFrameInfo info;
        HgLimbFit fit;
        char err[256];
        if (hg_frame_load(limb, &img, &info, err, sizeof err) != 0) { fprintf(stderr, "heliographia: %s\n", err); return 1; }
        int ok = hg_limb_fit(img, radius, &fit);
        printf("%s  %dx%d\n", limb, info.w, info.h);
        if (!ok) { printf(_("  sin limbo: %s\n"), fit.msg); pm_image_free(img); return 1; }
        printf(_("  centro (%.2f, %.2f)  radio %.2f px%s\n  rms %.3f px, %d de %d puntos, arco %.1f°\n"),
               fit.cx + 1, fit.cy + 1, fit.r, fit.fixed_radius ? _(" (fijo)") : "", fit.rms, fit.ninliers, fit.npoints,
               fit.span_deg);
        if (fit.msg[0]) printf("  %s\n", fit.msg);
        if (!fit.fixed_radius && info.jd > 0) {
            HgSunEphem e;
            hg_sun_ephem(info.jd, &e);
            char d[40];
            hg_fmt_iso(info.jd, d, sizeof d, ' ');
            printf(_("  escala %.4f″/px (semidiámetro %.2f″ el %s UT)\n"), e.sd_arcsec / fit.r, e.sd_arcsec, d);
        }
        pm_image_free(img);
    }

    HgInstruments L = { 0 };
    char ip[1200];
    instruments_path(ip, sizeof ip);
    hg_instruments_load(ip, &L);
    int rc = 0;

    if (instruments) {
        if (!L.n) printf(_("No hay instrumentos. Se cargan en la ventana (Observación → Instrumentos).\n"));
        for (int i = 0; i < L.n; i++) {
            HgInstrument *in = &L.v[i];
            printf(_("%-28s %s\n    %s, %s, escala %.4f″/px, k %.3f%s\n"), in->id, in->name, hg_band_name(in->band),
                   hg_method_name(in->method), hg_instrument_scale(in), in->k, in->k_provisional ? _(" (provisional)") : "");
        }
    }

    if (list) {
        int n;
        char **v = hg_obs_list(hg_data_dir(), &n);
        for (int i = 0; i < n; i++) {
            char err[256], d[40];
            HgObs *o = hg_obs_load(v[i], err, sizeof err);
            if (!o) continue;
            int g, f;
            hg_obs_count(o, &g, &f);
            hg_fmt_iso(o->jd, d, sizeof d, ' ');
            printf("%-44s %s  g %2d f %3d R %6.1f %s %s\n", o->id, d, g, f, hg_obs_r(o), o->sealed ? "sellada" : "abierta",
                   o->instr.name);
            hg_obs_free(o);
        }
        hg_strv_free(v, n);
    }

    if (new_obs) {
        HgInstrument *in = hg_instruments_find(&L, instr_id);
        if (!in) {
            fprintf(stderr, _("heliographia: --new necesita --instrument con uno de: "));
            for (int i = 0; i < L.n; i++) fprintf(stderr, "%s%s", i ? ", " : "", L.v[i].id);
            fprintf(stderr, "%s\n", L.n ? "" : _("(no hay instrumentos)"));
            hg_instruments_free(&L);
            return 2;
        }
        HgObs *o = hg_obs_new(hg_data_dir(), jd, in, observer ? observer : g_get_real_name());
        hg_mkdirs(o->dir);
        rc |= do_import(o, files, nfiles, fixed) ? 1 : 0;
        rc |= do_videos(o, videos, nvideos, fixed, &sopts) ? 1 : 0;
        char err[256];
        if (hg_save(o, err, sizeof err) != 0) { fprintf(stderr, "heliographia: %s\n", err); rc = 1; }
        else print_obs(o);
        hg_obs_free(o);
    } else if (obs_ref) {
        HgObs *o = open_obs(obs_ref);
        if (!o) rc = 1;
        else {
            rc |= do_import(o, files, nfiles, fixed) ? 1 : 0;
            rc |= do_videos(o, videos, nvideos, fixed, &sopts) ? 1 : 0;
            char err[256];
            if (hg_save(o, err, sizeof err) != 0) { fprintf(stderr, "heliographia: %s\n", err); rc = 1; }
            print_obs(o);
            hg_obs_free(o);
        }
    }

    if (show) {
        HgObs *o = open_obs(show);
        if (o) { print_obs(o); hg_obs_free(o); } else rc = 1;
    }

    if (seal) {
        HgObs *o = open_obs(seal);
        if (!o) rc = 1;
        else {
            char err[256];
            if (!hg_obs_seal(o)) printf(_("%s ya estaba sellada.\n"), o->id);
            else if (hg_save(o, err, sizeof err) != 0) { fprintf(stderr, "heliographia: %s\n", err); rc = 1; }
            else print_obs(o);
            hg_obs_free(o);
        }
    }
    hg_instruments_free(&L);
    return rc;
}
