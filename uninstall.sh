#!/bin/sh
# Desinstala Heliographia: el programa, sus datos, las traducciones, el menú y el ícono. Después pregunta si se borran
# también los archivos del usuario (observaciones, cuadros apilados, instrumentos, configuración y caché).
#
#   ./uninstall.sh                     lo instalado en /usr/local (o donde esté el programa)
#   ./uninstall.sh --prefix /usr       otro PREFIX
#   ./uninstall.sh --purge             sin preguntar: borra también los archivos del usuario
#   ./uninstall.sh --keep-user-files   sin preguntar: los deja
#
# Si lo instalado es de root, correrlo con sudo: los archivos del usuario que se borran son los de quien llamó a sudo.
# Make install también lo copia en PREFIX/share/heliographia/uninstall.sh, para usarlo sin el código fuente.

APP=heliographia
NAME=Heliographia
PREFIX=
USERFILES=ask   # ask, purge o keep

while [ $# -gt 0 ]; do
    case "$1" in
    --prefix) PREFIX=$2; shift ;;
    --prefix=*) PREFIX=${1#--prefix=} ;;
    --purge) USERFILES=purge ;;
    --keep-user-files) USERFILES=keep ;;
    -h|--help) sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "uninstall.sh: opción desconocida: $1 (ver --help)" >&2; exit 2 ;;
    esac
    shift
done

# El PREFIX: el que se dio, el del programa que está en el PATH o /usr/local.
if [ -z "$PREFIX" ]; then
    bin=$(command -v $APP 2>/dev/null)
    case "$bin" in
    */bin/$APP) PREFIX=${bin%/bin/$APP} ;;
    *) PREFIX=/usr/local ;;
    esac
fi
SHARE=$PREFIX/share

ask() {   # ask "pregunta"  → 0 si contesta sí (s, si, sí, y, yes); por omisión, no
    printf '%s [s/N] ' "$1"
    read -r r || return 1
    case "$r" in [sSyY]|[sS][iI]|[sS]í|[yY][eE][sS]) return 0 ;; *) return 1 ;; esac
}

gone=0
remove() {   # remove ruta...  (archivos o carpetas; avisa lo que borra)
    for p in "$@"; do
        [ -e "$p" ] || [ -L "$p" ] || continue
        if rm -rf "$p" 2>/dev/null && [ ! -e "$p" ]; then
            echo "  borrado  $p"
            gone=$((gone + 1))
        else
            echo "  no se pudo borrar $p (¿hace falta sudo?)" >&2
            failed=1
        fi
    done
}

# ------------------------------------------------------------------ lo instalado
echo "Desinstalando $NAME de $PREFIX"
failed=0
remove "$PREFIX/bin/$APP" "$SHARE/$APP" "$SHARE/doc/$APP" "$SHARE/applications/$APP.desktop"
for mo in "$SHARE"/locale/*/LC_MESSAGES/$APP.mo; do remove "$mo"; done
for icon in "$SHARE"/icons/hicolor/*/apps/$APP.png "$SHARE"/icons/hicolor/scalable/apps/$APP.svg; do
    remove "$icon"
done
if [ -f "$SHARE/icons/hicolor/icon-theme.cache" ] && command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q -f -t "$SHARE/icons/hicolor" 2>/dev/null || true
fi
[ $gone -eq 0 ] && [ $failed -eq 0 ] && echo "  no había nada de $NAME instalado en $PREFIX"
if [ $failed -ne 0 ]; then
    echo "Faltó permiso para borrar parte de lo instalado: volvé a correrlo con sudo." >&2
    exit 1
fi

# ------------------------------------------------------------------ los archivos del usuario
# Con sudo, los del usuario que lo llamó (no los de root); las variables XDG solo cuentan sin sudo.
if [ -n "$SUDO_USER" ] && [ "$SUDO_USER" != root ]; then
    home=$(eval echo "~$SUDO_USER")
    config=$home/.config data=$home/.local/share cache=$home/.cache
else
    home=$HOME
    config=${XDG_CONFIG_HOME:-$home/.config} data=${XDG_DATA_HOME:-$home/.local/share} cache=${XDG_CACHE_HOME:-$home/.cache}
fi
decide() {   # decide "pregunta" → 0 si se borra
    case $USERFILES in
    purge) return 0 ;;
    keep) return 1 ;;
    *) [ -t 0 ] && ask "$1" ;;
    esac
}

found=0
for d in "$data/$APP" "$config/$APP" "$cache/$APP"; do [ -e "$d" ] && found=1; done
if [ $found -eq 1 ]; then
    echo
    echo "Quedan tus archivos de $NAME (observaciones con sus tarjetas y cuadros apilados, instrumentos, configuración y caché):"
    for d in "$data/$APP" "$config/$APP" "$cache/$APP"; do
        [ -e "$d" ] && echo "  $d  ($(du -sh "$d" 2>/dev/null | cut -f1))"
    done
    if decide "¿Borrarlos también?"; then remove "$data/$APP" "$config/$APP" "$cache/$APP"
    else echo "Se dejan donde están."; fi
else
    echo "No hay archivos de $NAME en $home."
fi

# El perfil compartido (observador, equipo, sitios) y el idioma son de toda la familia: solo se ofrece borrarlo si no
# queda instalada ninguna otra app de Sculptor Astro Soft.
shared=$config/sculptor-astro-soft
[ -d "$shared" ] || exit 0
others=""
for a in uranographia photometria astrographia heliographia selenographia planetographia telescopium mechanica \
         ephemerides; do
    [ $a = $APP ] && continue
    if [ -x "$PREFIX/bin/$a" ] || command -v $a >/dev/null 2>&1; then others="$others $a"; fi
done
echo
if [ -n "$others" ]; then
    echo "El perfil compartido de Sculptor Astro Soft (observador, equipo, sitios, idioma) queda en $shared:"
    echo "lo usan también las otras apps instaladas ($(echo $others | sed 's/ /, /g'))."
else
    echo "Queda el perfil compartido de Sculptor Astro Soft (observador, equipo, sitios, idioma) en $shared,"
    echo "y no hay otra app de la familia instalada."
    if decide "¿Borrarlo también?"; then remove "$shared"; else echo "Se deja donde está."; fi
fi
exit 0
