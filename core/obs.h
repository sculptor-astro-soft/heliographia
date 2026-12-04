/* Heliographia — instrumentos y observaciones.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 *
 * Una OBSERVACIÓN es una sesión con UN solo instrumento: varias imágenes
 * (cuadros) que cubren las zonas con manchas. Dos instrumentos en el mismo
 * día son dos observaciones, con su k y su R.
 *
 * Coordenadas de disco: cada mancha se guarda como (u, v) en radios solares,
 * con origen en el centro del disco, u hacia +x y v hacia +y de la imagen
 * (convención FITS, y hacia arriba). Como la cámara no se gira durante la
 * sesión y la escala es la del instrumento, pasar de un cuadro al disco es
 * solo restar el centro del limbo y dividir por el radio. Las coordenadas
 * heliográficas llegan cuando se resuelva la orientación (versión 0.3).
 *
 * En disco, cada observación es una carpeta con card.json (la tarjeta,
 * compatible con Wolf Counter), frames.json y features.json.
 */
#ifndef HG_OBS_H
#define HG_OBS_H

#include <stddef.h>

/* ---------- instrumentos ---------- */

typedef enum { HG_BAND_WHITE = 0, HG_BAND_CONTINUUM, HG_BAND_HALPHA, HG_BAND_CAK, HG_BAND_COUNT } HgBand;
typedef enum { HG_METHOD_IMAGING = 0, HG_METHOD_AFOCAL, HG_METHOD_PROJECTION, HG_METHOD_VISUAL, HG_METHOD_COUNT } HgMethod;

typedef struct {
    char   id[48];          /* identificador corto, sin espacios */
    char   name[96];        /* "Refractor 80 f/15 + SV205 + AstroSolar" */
    double aperture_mm, focal_mm;
    double pixel_um;        /* 0 si no corresponde (afocal) */
    double scale;           /* ″/px medida; 0 = calcular con focal y píxel */
    int    sensor_w, sensor_h;   /* 0 = sin controlar */
    char   filter[64];
    HgBand band;
    HgMethod method;
    int    mirror;          /* 1: imagen espejada (diagonal) */
    double k;               /* constante del observador con este instrumento */
    int    k_provisional;   /* 1 hasta que se ajuste con varias observaciones */
} HgInstrument;

const char *hg_band_id(HgBand b);          /* "blanca", "continuo", "halpha", "cak" */
const char *hg_band_name(HgBand b);        /* "Luz blanca"… */
int         hg_band_photosphere(HgBand b); /* 1: entra en el número de Wolf */
HgBand      hg_band_from_id(const char *s);
const char *hg_method_id(HgMethod m);
const char *hg_method_name(HgMethod m);
HgMethod    hg_method_from_id(const char *s);

void   hg_instrument_default(HgInstrument *in);
/* Escala en ″/px: la medida, o 206265·píxel/focal; 0 si no se sabe. */
double hg_instrument_scale(const HgInstrument *in);

typedef struct {
    HgInstrument *v;
    int n;
} HgInstruments;

int  hg_instruments_load(const char *path, HgInstruments *list);   /* 0 si no existe: lista vacía */
int  hg_instruments_save(const char *path, const HgInstruments *list);
void hg_instruments_free(HgInstruments *list);
HgInstrument *hg_instruments_find(const HgInstruments *list, const char *id);
HgInstrument *hg_instruments_add(HgInstruments *list, const HgInstrument *in);
void hg_instruments_remove(HgInstruments *list, const char *id);
/* Identificador a partir del nombre ("refractor-80-f-15-sv205"), único en la lista. */
void hg_instrument_make_id(const HgInstruments *list, const char *name, char *out, size_t len);

/* ---------- observación ---------- */

typedef enum { HG_PLACE_NONE = 0, HG_PLACE_LIMB, HG_PLACE_SPOTS, HG_PLACE_MANUAL } HgPlacement;

typedef struct {
    char   path[1024];      /* archivo de la imagen */
    double jd;              /* mitad de la exposición (UT); 0 si no se sabe */
    int    w, h;
    HgPlacement placement;
    double cx, cy, r;       /* centro y radio del disco en el cuadro (píxeles, 0-based, y arriba) */
    double rms, span_deg;
    int    npoints;
    int    use;             /* entra en el conteo */
    /* Cuadro apilado de un video (stack_used > 0): el archivo es el apilado sin realzar (FITS). */
    char   stack_video[1024];   /* video de origen */
    char   stack_enh[1024];     /* versión realzada, solo para ver ("" si no hay) */
    int    stack_used, stack_total, stack_ap;
    double stack_keep;
    int    video_w, video_h;    /* tamaño de los cuadros del video: es lo que se controla contra el sensor */
} HgFrame;

typedef enum { HG_SPOT_UMBRA = 0, HG_SPOT_PORE, HG_SPOT_PENUMBRA } HgSpotType;

typedef struct {
    int    id;
    double u, v;            /* coordenadas de disco (radios solares) */
    HgSpotType type;
    int    group;           /* id del grupo, 0 = sin grupo */
    int    frame;           /* índice del cuadro donde se marcó, −1 si ninguno */
    double area_px;         /* 0 si se marcó a mano */
    int    manual;
} HgSpot;

typedef struct {
    int  id;
    int  number;            /* número visible (1, 2, 3…) */
    char zurich[4];         /* "A"… "J" o "" */
    char mcintosh[4];       /* "Dkc" o "" */
    char noaa[8];           /* región NOAA asociada */
} HgGroup;

typedef struct {
    double jd;
    char   text[1024];
} HgNote;

typedef struct {
    char    id[64];         /* nombre de la carpeta */
    char    dir[1024];      /* carpeta en disco */
    double  jd;             /* fecha y hora de la observación (UT) */
    int     duration_min;
    char    observer[96];
    char    observer_original[96];
    char    instrument[48]; /* id del instrumento (no cambia) */
    HgInstrument instr;     /* copia del instrumento al crear la observación */
    int     seeing, transparency;   /* 1–5, 0 = sin dato */
    char    note[2048];
    double  k_used;         /* k con la que se calculó R al sellar */
    int     sealed;
    double  sealed_jd;
    HgNote *notes_after; int nnotes;   /* notas agregadas después del sello */
    HgFrame *frames; int nframes;
    HgSpot  *spots;  int nspots;
    HgGroup *groups; int ngroups;
    int     next_id;
    double  official_r;     /* número diario oficial (SILSO), NaN si no hay */
    int     official_provisional;
} HgObs;

HgObs *hg_obs_new(const char *datadir, double jd, const HgInstrument *instr, const char *observer);
void   hg_obs_free(HgObs *o);
int    hg_obs_save(HgObs *o, char *err, size_t errlen);
HgObs *hg_obs_load(const char *dir, char *err, size_t errlen);

/* Directorio de datos: $HELIOGRAPHIA_DATA, o $XDG_DATA_HOME/heliographia,
 * o ~/.local/share/heliographia. Se crea si no existe. */
const char *hg_data_dir(void);
void        hg_set_data_dir(const char *dir);
void        hg_mkdirs(const char *path);

/* Cuadros. Devuelve el índice nuevo, o −1 (mensaje en err) si el cuadro no
 * es del instrumento de la observación (tamaño del sensor, FOCALLEN,
 * XPIXSZ) o la observación está sellada. focal/pixel: de la cabecera, 0 si
 * no hay. */
int    hg_obs_add_frame(HgObs *o, const char *path, int w, int h, double jd,
                        double focal_mm, double pixel_um, char *err, size_t errlen);
/* Un apilado: el control de tamaño se hace con el del video (el apilado sale recortado a lo que
 * recibió peso), y el de focal y píxel con los del video si los trae. Los datos del apilado se copian
 * de *src (stack_*, video_w, video_h). */
int    hg_obs_add_stacked(HgObs *o, const char *path, int w, int h, double jd, const HgFrame *src,
                          double focal_mm, double pixel_um, char *err, size_t errlen);
void   hg_obs_remove_frame(HgObs *o, int index);

/* Radio del disco en píxeles para el instrumento y la fecha; 0 si la escala
 * no se conoce. */
double hg_obs_radius_px(const HgObs *o);

/* Manchas y grupos (no hacen nada si la observación está sellada). */
int    hg_obs_new_group(HgObs *o);                    /* id */
HgGroup *hg_obs_group(HgObs *o, int id);
int    hg_obs_add_spot(HgObs *o, int frame, double u, double v, HgSpotType t, int group);  /* id o −1 */
void   hg_obs_remove_spot(HgObs *o, int id);
HgSpot *hg_obs_spot(HgObs *o, int id);
/* Mancha más cercana a (u, v) dentro de tol (radios); −1 si ninguna. */
int    hg_obs_spot_near(const HgObs *o, double u, double v, double tol);
/* Mueve las manchas de un grupo a otro y borra el primero. */
void   hg_obs_merge_groups(HgObs *o, int from, int into);
/* Borra los grupos sin manchas (sin renumerar). */
void   hg_obs_drop_empty_groups(HgObs *o);
/* Borra los grupos sin manchas y renumera 1, 2, 3… por posición (de +u a −u). */
void   hg_obs_tidy_groups(HgObs *o);

/* Conteo: f = umbras + poros; g = grupos con al menos una. */
void   hg_obs_count(const HgObs *o, int *g, int *f);
int    hg_group_count(const HgObs *o, int group);
double hg_obs_k(const HgObs *o);    /* k vigente (la del sello si está sellada) */
double hg_obs_r(const HgObs *o);    /* k (10g + f) */

int    hg_obs_seal(HgObs *o);       /* 1 si se selló ahora */
int    hg_obs_add_note(HgObs *o, const char *text);

/* Lista de observaciones (carpetas) del directorio de datos, ordenadas por
 * fecha descendente. */
char **hg_obs_list(const char *datadir, int *n);
void   hg_strv_free(char **v, int n);

#endif
