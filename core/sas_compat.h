/*
 * sas_compat — lo que cambia entre Linux (o BSD) y Windows, en un solo lugar.  El mismo archivo en todas las
 * apps de escritorio de Sculptor Astro Soft; no usa GLib, así que sirve también al núcleo y a sus pruebas.
 *
 * En Linux y BSD no cambia nada: los nombres de POSIX siguen siendo los de siempre.
 *
 * En Windows, el código escribe las rutas en UTF-8, igual que en Linux, y este archivo hace que las funciones
 * de POSIX las entiendan: fopen, mkdir, rename, remove, unlink y opendir/readdir pasan por las versiones
 * «anchas» de Windows (_wfopen, CreateDirectoryW…), así que los nombres con tildes y eñes andan.  rename
 * reemplaza el destino si existe, como en POSIX.  Se incluye DESPUÉS de los encabezados del sistema.
 *
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 */
#ifndef SAS_COMPAT_H
#define SAS_COMPAT_H

#include <stddef.h>
#include <stdio.h>
#include <sys/stat.h>

/* La carpeta de datos del usuario, sin la app: $XDG_DATA_HOME o ~/.local/share; en Windows,
 * %LOCALAPPDATA% (la misma que usa GLib).  Devuelve out. */
char *sas_user_data_dir(char *out, size_t n);

/* La carpeta temporal: $TMPDIR o /tmp; en Windows, %TEMP%. */
char *sas_tmp_dir(char *out, size_t n);

/* ¿Es c un separador de carpetas?  '/', y en Windows también '\\'. */
#ifdef _WIN32
#define SAS_IS_SEP(c) ((c) == '/' || (c) == '\\')
#else
#define SAS_IS_SEP(c) ((c) == '/')
#endif

/* El último separador de carpetas de una ruta ('/', y en Windows también '\\'), o NULL. */
const char *sas_last_sep(const char *path);

/* En Windows, la carpeta de arriba de bin\ (donde están share\ y lib\); en Linux, 0 (usar DATADIR). */
int sas_prog_dir(char *out, size_t n);

/* Borra una carpeta con todo lo que tiene (como rm -rf).  0 si anduvo. */
int sas_rmtree(const char *path);

/* Windows: argv en UTF-8 (el de main viene en la página de códigos ANSI y pierde las eñes).
 * En Linux no hace nada. */
void sas_args_utf8(int *argc, char ***argv);

/* Windows: un programa con ventanas no tiene consola; si se lo llama desde una (modo de línea de
 * comandos), escribe en ella.  En Linux no hace nada. */
void sas_attach_console(void);

/* Windows: si el programa se cae, muestra un aviso con dónde fue (módulo y desplazamiento, y la pila) y lo
 * deja en %LOCALAPPDATA%\\<app>\\error.txt, para poder mandarlo.  En Linux no hace nada. */
void sas_crash_handler(const char *app);

/* Registra una fuente TTF solo para este proceso (Windows; en Linux lo hace fontconfig).  1 si anduvo. */
int sas_add_font(const char *path);

/* stat() con la ruta en UTF-8.  No se redefine stat porque también es el nombre de struct stat:
 * en Windows llena st_mode, st_size y st_mtime. */
int sas_stat(const char *path, struct stat *st);

#ifdef _WIN32

#include <dirent.h>

FILE *sas_fopen(const char *path, const char *mode);
int sas_mkdir(const char *path);
int sas_rename(const char *from, const char *to);
int sas_remove(const char *path);
int sas_fsync(int fd);
char *sas_strcasestr(const char *hay, const char *needle);
char *sas_mkdtemp(char *tmpl);

struct sas_dirent { char d_name[780]; };
typedef struct SasDir SasDir;
SasDir *sas_opendir(const char *path);
struct sas_dirent *sas_readdir(SasDir *d);
int sas_closedir(SasDir *d);

#define fopen(p, m)     sas_fopen(p, m)
#define mkdir(p, mode)  sas_mkdir(p)
#define rename(a, b)    sas_rename(a, b)
#define remove(p)       sas_remove(p)
#define unlink(p)       sas_remove(p)
#define fsync(fd)       sas_fsync(fd)
#define strcasestr(h, n) sas_strcasestr(h, n)
#define mkdtemp(t)      sas_mkdtemp(t)
#define DIR             SasDir
#define dirent          sas_dirent
#define opendir(p)      sas_opendir(p)
#define readdir(d)      sas_readdir(d)
#define closedir(d)     sas_closedir(d)

#endif /* _WIN32 */

#endif
