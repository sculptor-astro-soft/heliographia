#!/bin/sh
# Heliographia — desinstalar.
# © 2026 Santiago Roland, Sculptor Astro Soft. GNU General Public License, versión 3 o posterior.
#
# Borra todo lo que instaló `make install` (el programa, sus datos, traducciones, el menú, los íconos y
# la documentación) y después PREGUNTA si también se borran los archivos del usuario: las observaciones
# (~/.local/share/heliographia) y la configuración (~/.config/heliographia). Por omisión se conservan.
#
# Nunca toca ~/.config/sculptor-astro-soft/ (el idioma y el perfil del observador), que comparten todas
# las apps de la suite.
#
#   ./uninstall.sh                     busca dónde está instalado (si no, /usr/local)
#   ./uninstall.sh --prefix /usr       otro PREFIX, el mismo que se usó con make install
#   ./uninstall.sh --purge             borra también los archivos del usuario, sin preguntar
#   ./uninstall.sh --keep-data         conserva los archivos del usuario, sin preguntar
#   ./uninstall.sh --yes               no pide confirmación para lo instalado
#   ./uninstall.sh --dry-run           muestra lo que borraría, sin borrar nada
#
# Si el PREFIX no se puede escribir, se vuelve a llamar con sudo; los archivos del usuario que se
# borran son los de quien llamó a sudo, no los de root.

set -u
APP=heliographia
PREFIX=""
YES=0
DRY=0
DATA_MODE=ask        # ask | purge | keep

usage() {
    sed -n '2,22p' "$0" | sed 's/^# \{0,1\}//'
}

while [ $# -gt 0 ]; do
    case "$1" in
    --prefix) [ $# -ge 2 ] || { echo "uninstall.sh: falta el directorio de --prefix" >&2; exit 2; }
              PREFIX=$2; shift ;;
    --prefix=*) PREFIX=${1#--prefix=} ;;
    --purge) DATA_MODE=purge ;;
    --keep-data) DATA_MODE=keep ;;
    -y|--yes) YES=1 ;;
    -n|--dry-run) DRY=1 ;;
    -h|--help) usage; exit 0 ;;
    *) echo "uninstall.sh: opción desconocida: $1" >&2; usage >&2; exit 2 ;;
    esac
    shift
done

# Dónde está instalado: el PREFIX del programa que está en el PATH, o /usr/local.
if [ -z "$PREFIX" ]; then
    BIN=$(command -v "$APP" 2>/dev/null || true)
    case "$BIN" in
    */bin/$APP) PREFIX=${BIN%/bin/$APP} ;;
    *) PREFIX=/usr/local ;;
    esac
fi
PREFIX=${PREFIX%/}
[ -n "$PREFIX" ] || PREFIX=/

say() { printf '%s\n' "$*"; }

# Pregunta sí/no; $2 es la respuesta si se aprieta Enter. Sin terminal, la respuesta por omisión.
ask() {
    if [ ! -t 0 ]; then [ "$2" = s ]; return; fi
    if [ "$2" = s ]; then printf '%s [S/n] ' "$1"; else printf '%s [s/N] ' "$1"; fi
    read -r r || r=""
    [ -z "$r" ] && r=$2
    case "$r" in s|S|si|sí|Si|Sí|SI|y|Y|yes) return 0 ;; *) return 1 ;; esac
}

rm_path() {
    [ -e "$1" ] || [ -L "$1" ] || return 0
    if [ "$DRY" = 1 ]; then say "  borraría $1"; return 0; fi
    rm -rf -- "$1" && say "  borrado $1"
}

# ---------- lo instalado ----------

FILES="$PREFIX/bin/$APP
$PREFIX/share/$APP
$PREFIX/share/applications/$APP.desktop
$PREFIX/share/doc/$APP
$PREFIX/share/icons/hicolor/scalable/apps/$APP.svg"
for s in 16 22 24 32 48 64 128 256; do
    FILES="$FILES
$PREFIX/share/icons/hicolor/${s}x$s/apps/$APP.png"
done
for mo in "$PREFIX"/share/locale/*/LC_MESSAGES/$APP.mo; do
    [ -e "$mo" ] && FILES="$FILES
$mo"
done

FOUND=""
OLDIFS=$IFS
IFS='
'
for f in $FILES; do
    if [ -e "$f" ] || [ -L "$f" ]; then FOUND="$FOUND$f
"; fi
done
IFS=$OLDIFS

if [ -z "$FOUND" ]; then
    say "Heliographia no está instalada en $PREFIX (probá con --prefix)."
else
    if [ "$DRY" = 1 ]; then say "Borraría de $PREFIX (prueba, no se borra nada):"; else say "Se van a borrar de $PREFIX:"; fi
    printf '%s' "$FOUND" | sed 's/^/  /'
    if [ "$DRY" = 0 ] && [ "$YES" = 0 ] && ! ask "¿Desinstalar Heliographia?" s; then
        say "No se borró nada."
        exit 1
    fi
    # Sin permiso de escritura (por ejemplo /usr/local): de nuevo con sudo, que ya no pregunta lo mismo.
    if [ "$DRY" = 0 ] && [ "$(id -u)" != 0 ] && [ ! -w "$PREFIX/bin" ]; then
        if command -v sudo >/dev/null 2>&1; then
            say "Hace falta permiso de administrador para $PREFIX."
            case "$DATA_MODE" in purge) M=--purge ;; keep) M=--keep-data ;; *) M="" ;; esac
            exec sudo "$0" --prefix "$PREFIX" --yes $M
        fi
        say "No hay permiso para escribir en $PREFIX: correlo como root." >&2
        exit 1
    fi
    IFS='
'
    if [ "$DRY" = 0 ]; then for f in $FOUND; do rm_path "$f"; done; fi
    IFS=$OLDIFS
    # Carpetas que quedaron vacías (no se borra ninguna con otros archivos).
    if [ "$DRY" = 0 ]; then
        for s in 16x16 22x22 24x24 32x32 48x48 64x64 128x128 256x256 scalable; do
            rmdir "$PREFIX/share/icons/hicolor/$s/apps" 2>/dev/null || true
        done
    fi
    # La caché de íconos, si existe, para que el menú no muestre un ícono que ya no está.
    HC="$PREFIX/share/icons/hicolor"
    if [ "$DRY" = 0 ] && { [ -f "$HC/index.theme" ] || [ -f "$HC/icon-theme.cache" ]; } && \
       command -v gtk-update-icon-cache >/dev/null 2>&1; then
        gtk-update-icon-cache -q -f -t "$HC" 2>/dev/null || true
    fi
fi

# ---------- los archivos del usuario ----------

# Bajo sudo, son los del usuario que lo llamó.
UHOME=${HOME:-}
if [ "$(id -u)" = 0 ] && [ -n "${SUDO_USER:-}" ]; then
    UHOME=$(getent passwd "$SUDO_USER" 2>/dev/null | cut -d: -f6)
    [ -n "$UHOME" ] || UHOME=/home/$SUDO_USER
    XDG_DATA_HOME="" ; XDG_CONFIG_HOME="" ; HELIOGRAPHIA_DATA=""
fi
# La misma carpeta de datos que usa el programa (core/obs.c: hg_data_dir).
UDATA=${HELIOGRAPHIA_DATA:-${XDG_DATA_HOME:-$UHOME/.local/share}/$APP}
UCONF=${XDG_CONFIG_HOME:-$UHOME/.config}/$APP

if [ ! -e "$UDATA" ] && [ ! -e "$UCONF" ]; then
    say "No hay archivos del usuario de Heliographia."
    exit 0
fi

say ""
say "Archivos del usuario de Heliographia:"
if [ -e "$UDATA" ]; then
    N=$(find "$UDATA/observations" -name card.json 2>/dev/null | wc -l | tr -d ' ')
    SZ=$(du -sh "$UDATA" 2>/dev/null | cut -f1)
    if [ "$N" = 1 ]; then OBS="1 observación"; else OBS="$N observaciones"; fi
    say "  $UDATA  ($OBS, $SZ: tarjetas, cuadros apilados, instrumentos)"
fi
[ -e "$UCONF" ] && say "  $UCONF  (preferencias)"
say "  (~/.config/sculptor-astro-soft/, el idioma y el perfil compartidos con las otras apps, no se toca)"

case "$DATA_MODE" in
purge) DEL=1 ;;
keep) DEL=0 ;;
*) if ask "¿Borrar también estos archivos? Las observaciones no se pueden recuperar." n; then DEL=1; else DEL=0; fi ;;
esac

if [ "$DEL" = 1 ]; then
    rm_path "$UDATA"
    rm_path "$UCONF"
else
    say "Se conservan. Si se vuelve a instalar Heliographia, las observaciones siguen ahí."
fi
exit 0
