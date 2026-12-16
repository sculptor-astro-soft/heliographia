/*
 * sas_compat — ver sas_compat.h.  El mismo archivo en todas las apps de escritorio de Sculptor Astro Soft.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 */
#define _GNU_SOURCE
#undef DATADIR          /* en Windows, DATADIR es también un tipo de objidl.h */
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <shlobj.h>
#endif
#include "sas_compat.h"

const char *sas_last_sep(const char *path)
{
    const char *s = strrchr(path, '/');
#ifdef _WIN32
    const char *b = strrchr(path, '\\');
    if (b && (!s || b > s)) s = b;
#endif
    return s;
}

int sas_rmtree(const char *path)
{
    struct stat st;
    if (sas_stat(path, &st) != 0) return -1;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(path);
        struct dirent *e;
        while (d && (e = readdir(d))) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            size_t n = strlen(path) + strlen(e->d_name) + 2;
            char *sub = malloc(n);
            if (!sub) break;
            snprintf(sub, n, "%s/%s", path, e->d_name);
            sas_rmtree(sub);
            free(sub);
        }
        if (d) closedir(d);
#ifdef _WIN32
        return remove(path);
#else
        return rmdir(path);
#endif
    }
    return remove(path);
}

#ifndef _WIN32

void sas_args_utf8(int *argc, char ***argv) { (void)argc; (void)argv; }
void sas_crash_handler(const char *app) { (void)app; }
void sas_attach_console(void) {}

char *sas_user_data_dir(char *out, size_t n)
{
    const char *xdg = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    if (xdg && xdg[0]) snprintf(out, n, "%s", xdg);
    else snprintf(out, n, "%s/.local/share", home && home[0] ? home : "/tmp");
    return out;
}

char *sas_tmp_dir(char *out, size_t n)
{
    const char *t = getenv("TMPDIR");
    snprintf(out, n, "%s", t && t[0] ? t : "/tmp");
    return out;
}

int sas_prog_dir(char *out, size_t n) { (void)out; (void)n; return 0; }

int sas_stat(const char *path, struct stat *st) { return stat(path, st); }

int sas_add_font(const char *path) { (void)path; return 0; }

#else /* _WIN32 */

/* UTF-8 → UTF-16, en memoria nueva (liberar con free). */
static wchar_t *wide(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    if (n <= 0) { errno = EINVAL; return NULL; }
    wchar_t *w = malloc((size_t)n * sizeof *w);
    if (w) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    else errno = ENOMEM;
    return w;
}

static char *utf8(const wchar_t *w, char *out, size_t n)
{
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)n, NULL, NULL) && n) out[0] = 0;
    return out;
}

static void set_errno_win(void)
{
    switch (GetLastError()) {
    case ERROR_FILE_NOT_FOUND: case ERROR_PATH_NOT_FOUND: errno = ENOENT; break;
    case ERROR_ALREADY_EXISTS: case ERROR_FILE_EXISTS: errno = EEXIST; break;
    case ERROR_ACCESS_DENIED: case ERROR_SHARING_VIOLATION: errno = EACCES; break;
    case ERROR_DISK_FULL: errno = ENOSPC; break;
    default: errno = EIO;
    }
}

char *sas_user_data_dir(char *out, size_t n)
{
    wchar_t w[MAX_PATH];
    if (SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA | CSIDL_FLAG_CREATE, NULL, 0, w) == S_OK) return utf8(w, out, n);
    const char *e = getenv("LOCALAPPDATA");
    snprintf(out, n, "%s", e && e[0] ? e : ".");
    return out;
}

char *sas_tmp_dir(char *out, size_t n)
{
    wchar_t w[MAX_PATH + 1];
    DWORD k = GetTempPathW(MAX_PATH + 1, w);
    if (k == 0 || k > MAX_PATH) { snprintf(out, n, "."); return out; }
    if (k > 1 && (w[k - 1] == L'\\' || w[k - 1] == L'/')) w[k - 1] = 0;
    return utf8(w, out, n);
}

int sas_prog_dir(char *out, size_t n)
{
    wchar_t w[MAX_PATH];
    DWORD k = GetModuleFileNameW(NULL, w, MAX_PATH);
    if (k == 0 || k >= MAX_PATH) return 0;
    utf8(w, out, n);
    char *s = (char *)sas_last_sep(out);           /* …\bin\heliographia.exe → …\bin */
    if (s) *s = 0;
    s = (char *)sas_last_sep(out);
    if (s && !strcasecmp(s + 1, "bin")) *s = 0;    /* …\bin → … */
    return 1;
}

FILE *sas_fopen(const char *path, const char *mode)
{
    wchar_t *wp = wide(path), *wm = wide(mode);
    FILE *f = wp && wm ? _wfopen(wp, wm) : NULL;
    free(wp); free(wm);
    return f;
}

int sas_mkdir(const char *path)
{
    wchar_t *w = wide(path);
    if (!w) return -1;
    int r = CreateDirectoryW(w, NULL) ? 0 : (set_errno_win(), -1);
    free(w);
    return r;
}

int sas_stat(const char *path, struct stat *st)
{
    wchar_t *w = wide(path);
    if (!w) return -1;
    WIN32_FILE_ATTRIBUTE_DATA a;
    BOOL ok = GetFileAttributesExW(w, GetFileExInfoStandard, &a);
    free(w);
    if (!ok) { set_errno_win(); return -1; }
    memset(st, 0, sizeof *st);
    st->st_mode = (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? (S_IFDIR | 0755) : (S_IFREG | 0644);
    st->st_size = (off_t)(((unsigned long long)a.nFileSizeHigh << 32) | a.nFileSizeLow);
    unsigned long long t = ((unsigned long long)a.ftLastWriteTime.dwHighDateTime << 32) | a.ftLastWriteTime.dwLowDateTime;
    st->st_mtime = (time_t)(t / 10000000ULL - 11644473600ULL);
    return 0;
}

int sas_rename(const char *from, const char *to)
{
    wchar_t *a = wide(from), *b = wide(to);
    int r = a && b && MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED) ? 0 : (set_errno_win(), -1);
    free(a); free(b);
    return r;
}

int sas_remove(const char *path)
{
    wchar_t *w = wide(path);
    if (!w) return -1;
    DWORD at = GetFileAttributesW(w);
    BOOL ok = at != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_DIRECTORY) ? RemoveDirectoryW(w) : DeleteFileW(w);
    free(w);
    if (!ok) { set_errno_win(); return -1; }
    return 0;
}

void sas_args_utf8(int *argc, char ***argv)
{
    int n = 0;
    wchar_t **w = CommandLineToArgvW(GetCommandLineW(), &n);
    if (!w) return;
    char **v = calloc((size_t)n + 1, sizeof *v);
    for (int i = 0; v && i < n; i++) {
        int len = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, NULL, 0, NULL, NULL);
        v[i] = malloc(len > 0 ? (size_t)len : 1);
        if (v[i]) utf8(w[i], v[i], len > 0 ? (size_t)len : 1);
    }
    LocalFree(w);
    if (v) { *argc = n; *argv = v; }       /* queda hasta el final del programa */
}

static char crash_app[64];

/* «módulo+0x…» para una dirección */
static void where(void *addr, char *out, size_t n)
{
    HMODULE m = NULL;
    wchar_t w[MAX_PATH];
    char name[MAX_PATH * 3];
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCWSTR)addr, &m) && GetModuleFileNameW(m, w, MAX_PATH)) {
        utf8(w, name, sizeof name);
        const char *b = sas_last_sep(name);
        snprintf(out, n, "%s+0x%lx", b ? b + 1 : name, (unsigned long)((char *)addr - (char *)m));
    } else snprintf(out, n, "%p", addr);
}

static LONG WINAPI on_crash(EXCEPTION_POINTERS *ep)
{
    char msg[4096], w[600];
    size_t k = 0;
    where(ep->ExceptionRecord->ExceptionAddress, w, sizeof w);
    k += (size_t)snprintf(msg + k, sizeof msg - k, "%s se cerró por un error (código 0x%08lx) en %s.\r\n",
                          crash_app, (unsigned long)ep->ExceptionRecord->ExceptionCode, w);
#ifdef _M_IX86
    k += (size_t)snprintf(msg + k, sizeof msg - k, "\r\nPila:\r\n");
    void **fp = (void **)ep->ContextRecord->Ebp;     /* el código se compila con -fno-omit-frame-pointer */
    for (int i = 0; i < 24 && fp && !IsBadReadPtr(fp, 2 * sizeof *fp) && k < sizeof msg - 200; i++) {
        where(fp[1], w, sizeof w);
        k += (size_t)snprintf(msg + k, sizeof msg - k, "  %s\r\n", w);
        if ((void **)fp[0] <= fp) break;
        fp = (void **)fp[0];
    }
#endif
    char dir[800], path[900];
    snprintf(path, sizeof path, "%s\\%s", sas_user_data_dir(dir, sizeof dir), crash_app);
    sas_mkdir(path);
    snprintf(path + strlen(path), sizeof path - strlen(path), "\\error.txt");
    FILE *f = sas_fopen(path, "wb");
    if (f) { fputs(msg, f); fclose(f); }
    snprintf(msg + k, sizeof msg - k, "\r\nQuedó guardado en %s.", path);
    wchar_t *wm = wide(msg);
    if (wm) MessageBoxW(NULL, wm, L"Sculptor Astro Soft", MB_OK | MB_ICONERROR);
    free(wm);
    return EXCEPTION_EXECUTE_HANDLER;
}

void sas_crash_handler(const char *app)
{
    snprintf(crash_app, sizeof crash_app, "%s", app);
    SetUnhandledExceptionFilter(on_crash);
}

void sas_attach_console(void)
{
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        freopen("CONOUT$", "w", stdout);
        freopen("CONOUT$", "w", stderr);
    }
}

int sas_add_font(const char *path)
{
    wchar_t *w = wide(path);
    int n = w ? AddFontResourceExW(w, FR_PRIVATE, 0) : 0;
    free(w);
    return n > 0;
}

int sas_fsync(int fd) { return _commit(fd); }

char *sas_strcasestr(const char *hay, const char *needle)
{
    size_t n = strlen(needle);
    for (; *hay; hay++)
        if (!strncasecmp(hay, needle, n)) return (char *)hay;
    return n ? NULL : (char *)hay;
}

char *sas_mkdtemp(char *tmpl)
{
    size_t len = strlen(tmpl);
    if (len < 6 || strcmp(tmpl + len - 6, "XXXXXX")) { errno = EINVAL; return NULL; }
    static const char abc[] = "abcdefghijklmnopqrstuvwxyz0123456789";
    unsigned v = (unsigned)GetTickCount() ^ ((unsigned)GetCurrentProcessId() << 16);
    for (int tries = 0; tries < 100; tries++) {
        for (int i = 0; i < 6; i++) { v = v * 1103515245u + 12345u; tmpl[len - 6 + i] = abc[(v >> 16) % 36]; }
        if (sas_mkdir(tmpl) == 0) return tmpl;
        if (errno != EEXIST) return NULL;
    }
    return NULL;
}

struct SasDir { HANDLE h; int first; WIN32_FIND_DATAW fd; struct sas_dirent e; };

SasDir *sas_opendir(const char *path)
{
    size_t n = strlen(path);
    char *pat = malloc(n + 3);
    if (!pat) return NULL;
    snprintf(pat, n + 3, "%s%s*", path, n && (path[n - 1] == '/' || path[n - 1] == '\\') ? "" : "\\");
    wchar_t *w = wide(pat);
    free(pat);
    if (!w) return NULL;
    SasDir *d = calloc(1, sizeof *d);
    if (d) {
        d->h = FindFirstFileW(w, &d->fd);
        if (d->h == INVALID_HANDLE_VALUE) { set_errno_win(); free(d); d = NULL; }
        else d->first = 1;
    }
    free(w);
    return d;
}

struct sas_dirent *sas_readdir(SasDir *d)
{
    if (!d->first && !FindNextFileW(d->h, &d->fd)) return NULL;
    d->first = 0;
    utf8(d->fd.cFileName, d->e.d_name, sizeof d->e.d_name);
    return &d->e;
}

int sas_closedir(SasDir *d)
{
    if (!d) return -1;
    FindClose(d->h);
    free(d);
    return 0;
}

#endif /* _WIN32 */
