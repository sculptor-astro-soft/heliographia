/* Heliographia — instrumentos y observaciones.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#define _GNU_SOURCE
#include "obs.h"
#include "ephem.h"
#include "json.h"
#include "gettext.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* ---------- nombres ---------- */

static const char *BAND_ID[] = { "blanca", "continuo", "halpha", "cak" };
static const char *BAND_NAME[] = { N_("Luz blanca"), N_("Continuo (~540 nm)"), N_("H-alfa"), "Ca II K" };
static const char *METHOD_ID[] = { "imaging", "afocal", "projection", "visual" };
static const char *METHOD_NAME[] = { N_("Cámara a foco primario"), N_("Afocal (ocular + celular)"), N_("Proyección"), N_("Visual") };

const char *hg_band_id(HgBand b) { return b < HG_BAND_COUNT ? BAND_ID[b] : BAND_ID[0]; }
const char *hg_band_name(HgBand b) { return _(b < HG_BAND_COUNT ? BAND_NAME[b] : BAND_NAME[0]); }
int hg_band_photosphere(HgBand b) { return b == HG_BAND_WHITE || b == HG_BAND_CONTINUUM; }
HgBand hg_band_from_id(const char *s)
{
    for (int i = 0; i < HG_BAND_COUNT; i++) if (s && !strcmp(s, BAND_ID[i])) return (HgBand)i;
    return HG_BAND_WHITE;
}
const char *hg_method_id(HgMethod m) { return m < HG_METHOD_COUNT ? METHOD_ID[m] : METHOD_ID[0]; }
const char *hg_method_name(HgMethod m) { return _(m < HG_METHOD_COUNT ? METHOD_NAME[m] : METHOD_NAME[0]); }
HgMethod hg_method_from_id(const char *s)
{
    for (int i = 0; i < HG_METHOD_COUNT; i++) if (s && !strcmp(s, METHOD_ID[i])) return (HgMethod)i;
    return HG_METHOD_IMAGING;
}

static void copystr(char *dst, size_t n, const char *src)
{
    snprintf(dst, n, "%s", src ? src : "");
}

/* ---------- escritura JSON ---------- */

static void js(FILE *f, const char *s)
{
    fputc('"', f);
    for (const unsigned char *p = (const unsigned char *)(s ? s : ""); *p; p++) {
        switch (*p) {
        case '"': fputs("\\\"", f); break;
        case '\\': fputs("\\\\", f); break;
        case '\n': fputs("\\n", f); break;
        case '\r': fputs("\\r", f); break;
        case '\t': fputs("\\t", f); break;
        default:
            if (*p < 0x20) fprintf(f, "\\u%04x", *p);
            else fputc(*p, f);
        }
    }
    fputc('"', f);
}

static void jnum(FILE *f, double v)
{
    if (!isfinite(v)) fputs("null", f);
    else fprintf(f, "%.10g", v);
}

static void jdate(FILE *f, double jd)
{
    if (!(jd > 0)) { fputs("null", f); return; }
    char s[40];
    hg_fmt_iso(jd, s, sizeof s, 'T');
    js(f, s);
}

static FILE *open_tmp(const char *path, char *tmp, size_t n)
{
    snprintf(tmp, n, "%s.tmp%d", path, (int)getpid());
    return fopen(tmp, "w");
}

static int close_tmp(FILE *f, const char *tmp, const char *path)
{
    int bad = ferror(f);
    if (fclose(f) != 0) bad = 1;
    if (bad || rename(tmp, path) != 0) { remove(tmp); return -1; }
    return 0;
}

static double jget_date(const JVal *o, const char *key)
{
    double jd = 0;
    const char *s = json_str(json_get(o, key), NULL);
    if (s) hg_parse_iso(s, &jd);
    return jd;
}

/* ---------- instrumentos ---------- */

void hg_instrument_default(HgInstrument *in)
{
    memset(in, 0, sizeof *in);
    in->k = 1.0;
    in->k_provisional = 1;
}

double hg_instrument_scale(const HgInstrument *in)
{
    if (in->scale > 0) return in->scale;
    if (in->focal_mm > 0 && in->pixel_um > 0) return 206.264806 * in->pixel_um / in->focal_mm;
    return 0;
}

static void instr_write(FILE *f, const HgInstrument *in, const char *ind)
{
    fprintf(f, "{\n%s  \"id\": ", ind); js(f, in->id);
    fprintf(f, ",\n%s  \"name\": ", ind); js(f, in->name);
    fprintf(f, ",\n%s  \"aperture_mm\": ", ind); jnum(f, in->aperture_mm);
    fprintf(f, ",\n%s  \"focal_mm\": ", ind); jnum(f, in->focal_mm);
    fprintf(f, ",\n%s  \"pixel_um\": ", ind); jnum(f, in->pixel_um);
    fprintf(f, ",\n%s  \"scale_arcsec_px\": ", ind); jnum(f, in->scale);
    fprintf(f, ",\n%s  \"sensor_w\": %d, \"sensor_h\": %d", ind, in->sensor_w, in->sensor_h);
    fprintf(f, ",\n%s  \"filter\": ", ind); js(f, in->filter);
    fprintf(f, ",\n%s  \"band\": ", ind); js(f, hg_band_id(in->band));
    fprintf(f, ",\n%s  \"method\": ", ind); js(f, hg_method_id(in->method));
    fprintf(f, ",\n%s  \"mirror\": %s", ind, in->mirror ? "true" : "false");
    fprintf(f, ",\n%s  \"k\": ", ind); jnum(f, in->k);
    fprintf(f, ",\n%s  \"k_provisional\": %s\n%s}", ind, in->k_provisional ? "true" : "false", ind);
}

static void instr_read(const JVal *o, HgInstrument *in)
{
    hg_instrument_default(in);
    copystr(in->id, sizeof in->id, json_str(json_get(o, "id"), ""));
    copystr(in->name, sizeof in->name, json_str(json_get(o, "name"), ""));
    in->aperture_mm = json_num(json_get(o, "aperture_mm"), 0);
    in->focal_mm = json_num(json_get(o, "focal_mm"), 0);
    in->pixel_um = json_num(json_get(o, "pixel_um"), 0);
    in->scale = json_num(json_get(o, "scale_arcsec_px"), 0);
    in->sensor_w = (int)json_num(json_get(o, "sensor_w"), 0);
    in->sensor_h = (int)json_num(json_get(o, "sensor_h"), 0);
    copystr(in->filter, sizeof in->filter, json_str(json_get(o, "filter"), ""));
    in->band = hg_band_from_id(json_str(json_get(o, "band"), NULL));
    in->method = hg_method_from_id(json_str(json_get(o, "method"), NULL));
    in->mirror = json_bool(json_get(o, "mirror"), 0);
    in->k = json_num(json_get(o, "k"), 1.0);
    in->k_provisional = json_bool(json_get(o, "k_provisional"), 1);
}

int hg_instruments_load(const char *path, HgInstruments *list)
{
    list->v = NULL;
    list->n = 0;
    JVal *root = json_load(path);
    if (!root) return 0;
    const JVal *arr = json_get(root, "instruments");
    int n = json_len(arr);
    if (n > 0) list->v = calloc((size_t)n, sizeof *list->v);
    for (int i = 0; i < n && list->v; i++) {
        instr_read(json_at(arr, i), &list->v[list->n]);
        if (list->v[list->n].id[0]) list->n++;
    }
    json_free(root);
    return list->n;
}

int hg_instruments_save(const char *path, const HgInstruments *list)
{
    char tmp[1100];
    FILE *f = open_tmp(path, tmp, sizeof tmp);
    if (!f) return -1;
    fprintf(f, "{\n  \"format\": \"heliographia-instruments\", \"version\": 1,\n  \"instruments\": [");
    for (int i = 0; i < list->n; i++) {
        fputs(i ? ",\n    " : "\n    ", f);
        instr_write(f, &list->v[i], "    ");
    }
    fputs("\n  ]\n}\n", f);
    return close_tmp(f, tmp, path);
}

void hg_instruments_free(HgInstruments *list)
{
    free(list->v);
    list->v = NULL;
    list->n = 0;
}

HgInstrument *hg_instruments_find(const HgInstruments *list, const char *id)
{
    for (int i = 0; i < list->n; i++) if (id && !strcmp(list->v[i].id, id)) return &list->v[i];
    return NULL;
}

HgInstrument *hg_instruments_add(HgInstruments *list, const HgInstrument *in)
{
    HgInstrument *old = hg_instruments_find(list, in->id);
    if (old) { *old = *in; return old; }
    HgInstrument *v = realloc(list->v, (size_t)(list->n + 1) * sizeof *v);
    if (!v) return NULL;
    list->v = v;
    list->v[list->n] = *in;
    return &list->v[list->n++];
}

void hg_instruments_remove(HgInstruments *list, const char *id)
{
    for (int i = 0; i < list->n; i++)
        if (!strcmp(list->v[i].id, id)) {
            memmove(&list->v[i], &list->v[i + 1], (size_t)(list->n - i - 1) * sizeof *list->v);
            list->n--;
            return;
        }
}

void hg_instrument_make_id(const HgInstruments *list, const char *name, char *out, size_t len)
{
    char base[40];
    size_t k = 0;
    int dash = 1;
    for (const unsigned char *p = (const unsigned char *)name; *p && k < sizeof base - 1; p++) {
        if (isalnum(*p)) { base[k++] = (char)tolower(*p); dash = 0; }
        else if (*p >= 0x80) continue;              /* acentos: se omiten */
        else if (!dash) { base[k++] = '-'; dash = 1; }
    }
    while (k && base[k - 1] == '-') k--;
    base[k] = 0;
    if (!k) snprintf(base, sizeof base, "instrumento");
    snprintf(out, len, "%s", base);
    for (int i = 2; list && hg_instruments_find(list, out); i++) snprintf(out, len, "%s-%d", base, i);
}

/* ---------- directorios ---------- */

static char g_datadir[1024];

void hg_mkdirs(const char *path)
{
    char tmp[1024];
    snprintf(tmp, sizeof tmp, "%s", path);
    for (char *p = tmp + 1; *p; p++)
        if (*p == '/') { *p = 0; mkdir(tmp, 0755); *p = '/'; }
    mkdir(tmp, 0755);
}

void hg_set_data_dir(const char *dir)
{
    snprintf(g_datadir, sizeof g_datadir, "%s", dir);
    hg_mkdirs(g_datadir);
}

const char *hg_data_dir(void)
{
    if (g_datadir[0]) return g_datadir;
    const char *env = getenv("HELIOGRAPHIA_DATA"), *xdg = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    if (env && env[0]) snprintf(g_datadir, sizeof g_datadir, "%s", env);
    else if (xdg && xdg[0]) snprintf(g_datadir, sizeof g_datadir, "%s/heliographia", xdg);
    else snprintf(g_datadir, sizeof g_datadir, "%s/.local/share/heliographia", home ? home : "/tmp");
    hg_mkdirs(g_datadir);
    return g_datadir;
}

/* ---------- observación ---------- */

HgObs *hg_obs_new(const char *datadir, double jd, const HgInstrument *instr, const char *observer)
{
    HgObs *o = calloc(1, sizeof *o);
    if (!o) return NULL;
    o->jd = jd;
    o->instr = *instr;
    copystr(o->instrument, sizeof o->instrument, instr->id);
    copystr(o->observer, sizeof o->observer, observer);
    copystr(o->observer_original, sizeof o->observer_original, observer);
    o->k_used = instr->k;
    o->next_id = 1;
    o->official_r = NAN;
    int y, mo, d, h, mi;
    double s;
    hg_cal(jd + 0.5 / 86400.0, &y, &mo, &d, &h, &mi, &s);
    char base[64];
    snprintf(base, sizeof base, "%04d-%02d-%02d_%02d%02d_%.24s", y, mo, d, h, mi, instr->id);
    snprintf(o->id, sizeof o->id, "%s", base);
    for (int i = 2;; i++) {
        snprintf(o->dir, sizeof o->dir, "%s/observations/%s", datadir, o->id);
        struct stat st;
        if (stat(o->dir, &st) != 0) break;
        snprintf(o->id, sizeof o->id, "%.52s-%d", base, i % 100000);
    }
    return o;
}

void hg_obs_free(HgObs *o)
{
    if (!o) return;
    free(o->notes_after);
    free(o->frames);
    free(o->spots);
    free(o->groups);
    free(o);
}

static void write_card(FILE *f, const HgObs *o)
{
    int g, fc;
    hg_obs_count(o, &g, &fc);
    fprintf(f, "{\n  \"format\": \"wolfcounter-card\", \"version\": 1,\n  \"id\": "); js(f, o->id);
    fputs(",\n  \"observer\": ", f); js(f, o->observer);
    fputs(",\n  \"observer_original\": ", f); js(f, o->observer_original);
    fputs(",\n  \"date_ut\": ", f); jdate(f, o->jd);
    fprintf(f, ",\n  \"duration_min\": %d", o->duration_min);
    fputs(",\n  \"instrument\": ", f); js(f, o->instrument);
    fputs(",\n  \"instrument_name\": ", f); js(f, o->instr.name);
    fputs(",\n  \"band\": ", f); js(f, hg_band_id(o->instr.band));
    fputs(",\n  \"method\": ", f); js(f, hg_method_id(o->instr.method));
    fprintf(f, ",\n  \"seeing\": %d, \"transparency\": %d", o->seeing, o->transparency);
    fprintf(f, ",\n  \"g\": %d, \"f\": %d, \"k\": ", g, fc); jnum(f, hg_obs_k(o));
    fprintf(f, ", \"k_provisional\": %s, \"R\": ", o->instr.k_provisional ? "true" : "false");
    if (hg_band_photosphere(o->instr.band)) jnum(f, hg_obs_r(o)); else fputs("null", f);
    fputs(",\n  \"official\": { \"silso_daily\": ", f); jnum(f, o->official_r);
    fprintf(f, ", \"silso_provisional\": %s }", o->official_provisional ? "true" : "false");
    fputs(",\n  \"note\": ", f); js(f, o->note);
    fputs(",\n  \"sealed\": ", f); jdate(f, o->sealed ? o->sealed_jd : 0);
    fputs(",\n  \"notes_after\": [", f);
    for (int i = 0; i < o->nnotes; i++) {
        fputs(i ? ",\n    { \"date\": " : "\n    { \"date\": ", f); jdate(f, o->notes_after[i].jd);
        fputs(", \"text\": ", f); js(f, o->notes_after[i].text);
        fputs(" }", f);
    }
    fputs(o->nnotes ? "\n  ]" : "]", f);
    fputs(",\n  \"x_heliographia\": {\n    \"version\": 1,\n    \"next_id\": ", f);
    fprintf(f, "%d,\n    \"instrument\": ", o->next_id);
    instr_write(f, &o->instr, "    ");
    fputs("\n  }\n}\n", f);
}

static void write_frames(FILE *f, const HgObs *o)
{
    static const char *pl[] = { "none", "limb", "spots", "manual" };
    fputs("{\n  \"frames\": [", f);
    for (int i = 0; i < o->nframes; i++) {
        const HgFrame *fr = &o->frames[i];
        fputs(i ? ",\n    { \"path\": " : "\n    { \"path\": ", f); js(f, fr->path);
        fputs(", \"date_ut\": ", f); jdate(f, fr->jd);
        fprintf(f, ", \"jd\": "); jnum(f, fr->jd);
        fprintf(f, ",\n      \"w\": %d, \"h\": %d, \"placement\": \"%s\", \"use\": %s,\n      \"cx\": ",
                fr->w, fr->h, pl[fr->placement & 3], fr->use ? "true" : "false");
        jnum(f, fr->cx); fputs(", \"cy\": ", f); jnum(f, fr->cy);
        fputs(", \"r\": ", f); jnum(f, fr->r); fputs(", \"rms\": ", f); jnum(f, fr->rms);
        fputs(", \"span_deg\": ", f); jnum(f, fr->span_deg);
        fprintf(f, ", \"npoints\": %d", fr->npoints);
        if (fr->stack_used > 0) {
            fputs(",\n      \"stack\": { \"video\": ", f); js(f, fr->stack_video);
            fputs(", \"enhanced\": ", f); js(f, fr->stack_enh);
            fprintf(f, ", \"used\": %d, \"total\": %d, \"ap_px\": %d, \"keep_pct\": ", fr->stack_used,
                    fr->stack_total, fr->stack_ap);
            jnum(f, fr->stack_keep);
            fprintf(f, ", \"video_w\": %d, \"video_h\": %d }", fr->video_w, fr->video_h);
        }
        fputs(" }", f);
    }
    fputs(o->nframes ? "\n  ]\n}\n" : "]\n}\n", f);
}

static const char *SPOT_T[] = { "umbra", "pore", "penumbra" };

static void write_features(FILE *f, const HgObs *o)
{
    fputs("{\n  \"coordinates\": \"disk\",\n  \"groups\": [", f);
    for (int i = 0; i < o->ngroups; i++) {
        const HgGroup *g = &o->groups[i];
        fprintf(f, "%s{ \"id\": %d, \"number\": %d, \"zurich\": ", i ? ",\n    " : "\n    ", g->id, g->number);
        js(f, g->zurich); fputs(", \"mcintosh\": ", f); js(f, g->mcintosh);
        fputs(", \"noaa\": ", f); js(f, g->noaa); fputs(" }", f);
    }
    fputs(o->ngroups ? "\n  ],\n  \"spots\": [" : "],\n  \"spots\": [", f);
    for (int i = 0; i < o->nspots; i++) {
        const HgSpot *s = &o->spots[i];
        fprintf(f, "%s{ \"id\": %d, \"type\": \"%s\", \"u\": %.7f, \"v\": %.7f, \"group\": %d, \"frame\": %d, "
                   "\"area_px\": ", i ? ",\n    " : "\n    ", s->id, SPOT_T[s->type % 3], s->u, s->v, s->group, s->frame);
        jnum(f, s->area_px);
        fprintf(f, ", \"manual\": %s }", s->manual ? "true" : "false");
    }
    fputs(o->nspots ? "\n  ]\n}\n" : "]\n}\n", f);
}

int hg_obs_save(HgObs *o, char *err, size_t errlen)
{
    hg_mkdirs(o->dir);
    struct { const char *name; void (*fn)(FILE *, const HgObs *); } files[] = {
        { "frames.json", write_frames }, { "features.json", write_features }, { "card.json", write_card }
    };
    for (int i = 0; i < 3; i++) {
        char path[1100], tmp[1200];
        snprintf(path, sizeof path, "%s/%s", o->dir, files[i].name);
        FILE *f = open_tmp(path, tmp, sizeof tmp);
        if (!f) { snprintf(err, errlen, _("no se pudo escribir %s: %s"), path, strerror(errno)); return -1; }
        files[i].fn(f, o);
        if (close_tmp(f, tmp, path) != 0) { snprintf(err, errlen, _("no se pudo escribir %s"), path); return -1; }
    }
    return 0;
}

static JVal *load_in(const char *dir, const char *name)
{
    char path[1100];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    return json_load(path);
}

HgObs *hg_obs_load(const char *dir, char *err, size_t errlen)
{
    JVal *card = load_in(dir, "card.json");
    if (!card) { snprintf(err, errlen, _("no hay card.json en %s"), dir); return NULL; }
    HgObs *o = calloc(1, sizeof *o);
    if (!o) { json_free(card); return NULL; }
    snprintf(o->dir, sizeof o->dir, "%s", dir);
    copystr(o->id, sizeof o->id, json_str(json_get(card, "id"), ""));
    copystr(o->observer, sizeof o->observer, json_str(json_get(card, "observer"), ""));
    copystr(o->observer_original, sizeof o->observer_original, json_str(json_get(card, "observer_original"), o->observer));
    o->jd = jget_date(card, "date_ut");
    o->duration_min = (int)json_num(json_get(card, "duration_min"), 0);
    copystr(o->instrument, sizeof o->instrument, json_str(json_get(card, "instrument"), ""));
    o->seeing = (int)json_num(json_get(card, "seeing"), 0);
    o->transparency = (int)json_num(json_get(card, "transparency"), 0);
    copystr(o->note, sizeof o->note, json_str(json_get(card, "note"), ""));
    o->k_used = json_num(json_get(card, "k"), 1.0);
    o->sealed_jd = jget_date(card, "sealed");
    o->sealed = o->sealed_jd > 0;
    const JVal *off = json_get(card, "official");
    o->official_r = json_is(json_get(off, "silso_daily"), J_NUM) ? json_num(json_get(off, "silso_daily"), 0) : NAN;
    o->official_provisional = json_bool(json_get(off, "silso_provisional"), 0);
    const JVal *na = json_get(card, "notes_after");
    if (json_len(na) > 0) o->notes_after = calloc((size_t)json_len(na), sizeof *o->notes_after);
    for (int i = 0; i < json_len(na) && o->notes_after; i++) {
        o->notes_after[i].jd = jget_date(json_at(na, i), "date");
        copystr(o->notes_after[i].text, sizeof o->notes_after[i].text, json_str(json_get(json_at(na, i), "text"), ""));
        o->nnotes++;
    }
    const JVal *x = json_get(card, "x_heliographia");
    o->next_id = (int)json_num(json_get(x, "next_id"), 1);
    if (json_get(x, "instrument")) instr_read(json_get(x, "instrument"), &o->instr);
    else {
        /* Tarjeta de Wolf Counter: solo lo que trae la tarjeta. */
        hg_instrument_default(&o->instr);
        copystr(o->instr.id, sizeof o->instr.id, o->instrument);
        copystr(o->instr.name, sizeof o->instr.name, json_str(json_get(card, "instrument_name"), o->instrument));
        o->instr.band = hg_band_from_id(json_str(json_get(card, "band"), NULL));
        o->instr.method = hg_method_from_id(json_str(json_get(card, "method"), NULL));
        o->instr.k = o->k_used;
    }
    json_free(card);

    JVal *fj = load_in(dir, "frames.json");
    const JVal *fa = json_get(fj, "frames");
    if (json_len(fa) > 0) o->frames = calloc((size_t)json_len(fa), sizeof *o->frames);
    for (int i = 0; i < json_len(fa) && o->frames; i++) {
        const JVal *e = json_at(fa, i);
        HgFrame *fr = &o->frames[o->nframes++];
        copystr(fr->path, sizeof fr->path, json_str(json_get(e, "path"), ""));
        fr->jd = json_num(json_get(e, "jd"), 0);
        fr->w = (int)json_num(json_get(e, "w"), 0);
        fr->h = (int)json_num(json_get(e, "h"), 0);
        const char *pl = json_str(json_get(e, "placement"), "none");
        fr->placement = !strcmp(pl, "limb") ? HG_PLACE_LIMB : !strcmp(pl, "spots") ? HG_PLACE_SPOTS
                      : !strcmp(pl, "manual") ? HG_PLACE_MANUAL : HG_PLACE_NONE;
        fr->use = json_bool(json_get(e, "use"), 1);
        fr->cx = json_num(json_get(e, "cx"), 0);
        fr->cy = json_num(json_get(e, "cy"), 0);
        fr->r = json_num(json_get(e, "r"), 0);
        fr->rms = json_num(json_get(e, "rms"), 0);
        fr->span_deg = json_num(json_get(e, "span_deg"), 0);
        fr->npoints = (int)json_num(json_get(e, "npoints"), 0);
        const JVal *st = json_get(e, "stack");
        if (st) {
            copystr(fr->stack_video, sizeof fr->stack_video, json_str(json_get(st, "video"), ""));
            copystr(fr->stack_enh, sizeof fr->stack_enh, json_str(json_get(st, "enhanced"), ""));
            fr->stack_used = (int)json_num(json_get(st, "used"), 1);
            if (fr->stack_used < 1) fr->stack_used = 1;
            fr->stack_total = (int)json_num(json_get(st, "total"), 0);
            fr->stack_ap = (int)json_num(json_get(st, "ap_px"), 0);
            fr->stack_keep = json_num(json_get(st, "keep_pct"), 0);
            fr->video_w = (int)json_num(json_get(st, "video_w"), 0);
            fr->video_h = (int)json_num(json_get(st, "video_h"), 0);
        }
    }
    json_free(fj);

    JVal *ft = load_in(dir, "features.json");
    const JVal *ga = json_get(ft, "groups"), *sa = json_get(ft, "spots");
    if (json_len(ga) > 0) o->groups = calloc((size_t)json_len(ga), sizeof *o->groups);
    for (int i = 0; i < json_len(ga) && o->groups; i++) {
        const JVal *e = json_at(ga, i);
        HgGroup *g = &o->groups[o->ngroups++];
        g->id = (int)json_num(json_get(e, "id"), 0);
        g->number = (int)json_num(json_get(e, "number"), 0);
        copystr(g->zurich, sizeof g->zurich, json_str(json_get(e, "zurich"), ""));
        copystr(g->mcintosh, sizeof g->mcintosh, json_str(json_get(e, "mcintosh"), ""));
        copystr(g->noaa, sizeof g->noaa, json_str(json_get(e, "noaa"), ""));
    }
    if (json_len(sa) > 0) o->spots = calloc((size_t)json_len(sa), sizeof *o->spots);
    for (int i = 0; i < json_len(sa) && o->spots; i++) {
        const JVal *e = json_at(sa, i);
        HgSpot *s = &o->spots[o->nspots++];
        s->id = (int)json_num(json_get(e, "id"), 0);
        const char *t = json_str(json_get(e, "type"), "umbra");
        s->type = !strcmp(t, "pore") ? HG_SPOT_PORE : !strcmp(t, "penumbra") ? HG_SPOT_PENUMBRA : HG_SPOT_UMBRA;
        s->u = json_num(json_get(e, "u"), 0);
        s->v = json_num(json_get(e, "v"), 0);
        s->group = (int)json_num(json_get(e, "group"), 0);
        s->frame = (int)json_num(json_get(e, "frame"), -1);
        s->area_px = json_num(json_get(e, "area_px"), 0);
        s->manual = json_bool(json_get(e, "manual"), 1);
    }
    json_free(ft);
    /* next_id debe superar todos los id usados. */
    for (int i = 0; i < o->nspots; i++) if (o->spots[i].id >= o->next_id) o->next_id = o->spots[i].id + 1;
    for (int i = 0; i < o->ngroups; i++) if (o->groups[i].id >= o->next_id) o->next_id = o->groups[i].id + 1;
    return o;
}

/* ---------- cuadros ---------- */

/* Tamaño del sensor que tomó el cuadro: el del video si es un apilado. */
static void frame_sensor(const HgFrame *fr, int *w, int *h)
{
    *w = fr->stack_used > 0 && fr->video_w > 0 ? fr->video_w : fr->w;
    *h = fr->stack_used > 0 && fr->video_h > 0 ? fr->video_h : fr->h;
}

static int add_checked(HgObs *o, const char *path, int w, int h, int sw, int sh, double jd, double focal_mm,
                       double pixel_um, char *err, size_t errlen)
{
    if (o->sealed) { snprintf(err, errlen, _("la observación está sellada")); return -1; }
    const HgInstrument *in = &o->instr;
    if (in->sensor_w > 0 && (sw != in->sensor_w || sh != in->sensor_h)) {
        snprintf(err, errlen, _("%dx%d px no es el tamaño de %s (%dx%d)"), sw, sh, in->name, in->sensor_w, in->sensor_h);
        return -1;
    }
    if (o->nframes > 0) {
        int fw, fh;
        frame_sensor(&o->frames[0], &fw, &fh);
        if (sw != fw || sh != fh) {
            snprintf(err, errlen, _("%dx%d px no coincide con los cuadros de la observación (%dx%d)"), sw, sh, fw, fh);
            return -1;
        }
    }
    if (focal_mm > 0 && in->focal_mm > 0 && fabs(focal_mm / in->focal_mm - 1) > 0.05) {
        snprintf(err, errlen, _("FOCALLEN = %.0f mm no es la focal de %s (%.0f mm)"), focal_mm, in->name, in->focal_mm);
        return -1;
    }
    if (pixel_um > 0 && in->pixel_um > 0 && fabs(pixel_um / in->pixel_um - 1) > 0.05) {
        snprintf(err, errlen, _("XPIXSZ = %.2f µm no es el píxel de %s (%.2f µm)"), pixel_um, in->name, in->pixel_um);
        return -1;
    }
    for (int i = 0; i < o->nframes; i++)
        if (!strcmp(o->frames[i].path, path)) { snprintf(err, errlen, _("ya está en la observación")); return -1; }
    HgFrame *v = realloc(o->frames, (size_t)(o->nframes + 1) * sizeof *v);
    if (!v) { snprintf(err, errlen, _("sin memoria")); return -1; }
    o->frames = v;
    HgFrame *fr = &o->frames[o->nframes];
    memset(fr, 0, sizeof *fr);
    copystr(fr->path, sizeof fr->path, path);
    fr->jd = jd;
    fr->w = w;
    fr->h = h;
    fr->use = 1;
    return o->nframes++;
}

int hg_obs_add_frame(HgObs *o, const char *path, int w, int h, double jd,
                     double focal_mm, double pixel_um, char *err, size_t errlen)
{
    return add_checked(o, path, w, h, w, h, jd, focal_mm, pixel_um, err, errlen);
}

int hg_obs_add_stacked(HgObs *o, const char *path, int w, int h, double jd, const HgFrame *src,
                       double focal_mm, double pixel_um, char *err, size_t errlen)
{
    int idx = add_checked(o, path, w, h, src->video_w, src->video_h, jd, focal_mm, pixel_um, err, errlen);
    if (idx < 0) return -1;
    HgFrame *fr = &o->frames[idx];
    copystr(fr->stack_video, sizeof fr->stack_video, src->stack_video);
    copystr(fr->stack_enh, sizeof fr->stack_enh, src->stack_enh);
    fr->stack_used = src->stack_used > 0 ? src->stack_used : 1;
    fr->stack_total = src->stack_total;
    fr->stack_ap = src->stack_ap;
    fr->stack_keep = src->stack_keep;
    fr->video_w = src->video_w;
    fr->video_h = src->video_h;
    return idx;
}

void hg_obs_remove_frame(HgObs *o, int index)
{
    if (o->sealed || index < 0 || index >= o->nframes) return;
    memmove(&o->frames[index], &o->frames[index + 1], (size_t)(o->nframes - index - 1) * sizeof *o->frames);
    o->nframes--;
    for (int i = 0; i < o->nspots; i++) {
        if (o->spots[i].frame == index) o->spots[i].frame = -1;
        else if (o->spots[i].frame > index) o->spots[i].frame--;
    }
}

double hg_obs_radius_px(const HgObs *o)
{
    double sc = hg_instrument_scale(&o->instr);
    if (!(sc > 0)) return 0;
    HgSunEphem e;
    hg_sun_ephem(o->jd, &e);
    return e.sd_arcsec / sc;
}

/* ---------- manchas y grupos ---------- */

int hg_obs_new_group(HgObs *o)
{
    if (o->sealed) return 0;
    HgGroup *v = realloc(o->groups, (size_t)(o->ngroups + 1) * sizeof *v);
    if (!v) return 0;
    o->groups = v;
    HgGroup *g = &o->groups[o->ngroups++];
    memset(g, 0, sizeof *g);
    g->id = o->next_id++;
    int maxn = 0;
    for (int i = 0; i < o->ngroups - 1; i++) if (o->groups[i].number > maxn) maxn = o->groups[i].number;
    g->number = maxn + 1;
    return g->id;
}

HgGroup *hg_obs_group(HgObs *o, int id)
{
    for (int i = 0; i < o->ngroups; i++) if (o->groups[i].id == id) return &o->groups[i];
    return NULL;
}

int hg_obs_add_spot(HgObs *o, int frame, double u, double v, HgSpotType t, int group)
{
    if (o->sealed) return -1;
    if (!hg_obs_group(o, group)) group = hg_obs_new_group(o);
    HgSpot *s = realloc(o->spots, (size_t)(o->nspots + 1) * sizeof *s);
    if (!s) return -1;
    o->spots = s;
    HgSpot *n = &o->spots[o->nspots++];
    memset(n, 0, sizeof *n);
    n->id = o->next_id++;
    n->u = u; n->v = v; n->type = t; n->group = group; n->frame = frame; n->manual = 1;
    return n->id;
}

HgSpot *hg_obs_spot(HgObs *o, int id)
{
    for (int i = 0; i < o->nspots; i++) if (o->spots[i].id == id) return &o->spots[i];
    return NULL;
}

void hg_obs_remove_spot(HgObs *o, int id)
{
    if (o->sealed) return;
    for (int i = 0; i < o->nspots; i++)
        if (o->spots[i].id == id) {
            memmove(&o->spots[i], &o->spots[i + 1], (size_t)(o->nspots - i - 1) * sizeof *o->spots);
            o->nspots--;
            return;
        }
}

int hg_obs_spot_near(const HgObs *o, double u, double v, double tol)
{
    int best = -1;
    double bd = tol;
    for (int i = 0; i < o->nspots; i++) {
        double d = hypot(o->spots[i].u - u, o->spots[i].v - v);
        if (d <= bd) { bd = d; best = o->spots[i].id; }
    }
    return best;
}

void hg_obs_merge_groups(HgObs *o, int from, int into)
{
    if (o->sealed || from == into || !hg_obs_group(o, into)) return;
    for (int i = 0; i < o->nspots; i++) if (o->spots[i].group == from) o->spots[i].group = into;
    hg_obs_tidy_groups(o);
}

typedef struct { int idx; double u; } GPos;
static int cmp_gpos(const void *a, const void *b)
{
    double x = ((const GPos *)a)->u, y = ((const GPos *)b)->u;
    return (x > y) - (x < y);
}

void hg_obs_drop_empty_groups(HgObs *o)
{
    if (o->sealed) return;
    int k = 0;
    for (int i = 0; i < o->ngroups; i++) {
        int any = 0;   /* se conserva si tiene alguna marca, aunque sea solo penumbra */
        for (int j = 0; j < o->nspots && !any; j++) any = o->spots[j].group == o->groups[i].id;
        if (any) o->groups[k++] = o->groups[i];
    }
    o->ngroups = k;
}

void hg_obs_tidy_groups(HgObs *o)
{
    if (o->sealed) return;
    hg_obs_drop_empty_groups(o);
    int k = o->ngroups;
    GPos *p = malloc((size_t)(k ? k : 1) * sizeof *p);
    if (!p) return;
    for (int i = 0; i < k; i++) {
        double su = 0;
        int n = 0;
        for (int j = 0; j < o->nspots; j++) if (o->spots[j].group == o->groups[i].id) { su += o->spots[j].u; n++; }
        p[i].idx = i;
        p[i].u = n ? su / n : 0;
    }
    qsort(p, (size_t)k, sizeof *p, cmp_gpos);
    for (int i = 0; i < k; i++) o->groups[p[i].idx].number = i + 1;
    free(p);
}

int hg_group_count(const HgObs *o, int group)
{
    int f = 0;
    for (int i = 0; i < o->nspots; i++)
        if (o->spots[i].group == group && o->spots[i].type != HG_SPOT_PENUMBRA) f++;
    return f;
}

void hg_obs_count(const HgObs *o, int *g, int *f)
{
    *g = 0;
    *f = 0;
    for (int i = 0; i < o->ngroups; i++) {
        int n = hg_group_count(o, o->groups[i].id);
        if (n > 0) { (*g)++; *f += n; }
    }
}

double hg_obs_k(const HgObs *o)
{
    return o->sealed ? o->k_used : o->instr.k;
}

double hg_obs_r(const HgObs *o)
{
    int g, f;
    hg_obs_count(o, &g, &f);
    return hg_obs_k(o) * (10.0 * g + f);
}

int hg_obs_seal(HgObs *o)
{
    if (o->sealed) return 0;
    hg_obs_tidy_groups(o);
    o->k_used = o->instr.k;
    o->sealed_jd = hg_jd_now();
    o->sealed = 1;
    return 1;
}

int hg_obs_add_note(HgObs *o, const char *text)
{
    if (!text || !text[0]) return -1;
    if (!o->sealed) {
        /* Antes del sello, la nota va a la nota de la observación. */
        size_t l = strlen(o->note);
        snprintf(o->note + l, sizeof o->note - l, "%s%s", l ? "\n" : "", text);
        return 0;
    }
    HgNote *v = realloc(o->notes_after, (size_t)(o->nnotes + 1) * sizeof *v);
    if (!v) return -1;
    o->notes_after = v;
    o->notes_after[o->nnotes].jd = hg_jd_now();
    copystr(o->notes_after[o->nnotes].text, sizeof o->notes_after[o->nnotes].text, text);
    o->nnotes++;
    return 0;
}

/* ---------- lista ---------- */

static int cmp_desc(const void *a, const void *b)
{
    return strcmp(*(char *const *)b, *(char *const *)a);
}

char **hg_obs_list(const char *datadir, int *n)
{
    char dir[1100];
    snprintf(dir, sizeof dir, "%s/observations", datadir);
    *n = 0;
    DIR *d = opendir(dir);
    if (!d) return NULL;
    char **v = NULL;
    int cap = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char card[1400];
        struct stat st;
        snprintf(card, sizeof card, "%s/%s/card.json", dir, e->d_name);
        if (stat(card, &st) != 0) continue;
        if (*n == cap) {
            cap = cap ? cap * 2 : 32;
            char **nv = realloc(v, (size_t)cap * sizeof *nv);
            if (!nv) break;
            v = nv;
        }
        char full[1400];
        snprintf(full, sizeof full, "%s/%s", dir, e->d_name);
        v[(*n)++] = strdup(full);
    }
    closedir(d);
    if (*n) qsort(v, (size_t)*n, sizeof *v, cmp_desc);
    return v;
}

void hg_strv_free(char **v, int n)
{
    for (int i = 0; i < n; i++) free(v[i]);
    free(v);
}
