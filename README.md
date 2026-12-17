# Heliographia

<img src="docs/banner.png" alt="Heliographia: la pantalla con la que arranca" width="600">

*Solar observing: Wolf number, heliographic mapping of sunspots and rotation*

**Heliographia** sirve para observar manchas solares y contar el número de Wolf, en el escritorio (GNU/Linux, BSD y
Windows). Una observación no es una sola imagen sino **varias**: con un refractor de focal larga el disco solar no
entra en un cuadro, así que la sesión son varios cuadros que cubren las zonas con manchas. El programa ubica cada
cuadro sobre el disco, junta las marcas de todos sin contar dos veces lo que aparece en zonas superpuestas, y calcula
R = k (10g + f). El nombre recuerda la *héliographie* de Niépce, y también lo que hace el programa: dibujar el Sol.

Es parte de la suite [Sculptor Observatorium](https://github.com/sculptor-astro-soft/observatorium) de Sculptor Astro
Soft, que reúne los programas de escritorio. Es la hermana de escritorio de Wolf Counter (Android): las observaciones
son las mismas tarjetas, con el mismo sello. Está escrita en C con GTK2 y Cairo, sin otras dependencias, y es
liviana: tiene en memoria un solo cuadro por vez.

**Página oficial:** [sculptor-astro.net/escritorio/heliographia.html](https://sculptor-astro.net/escritorio/heliographia.html)

![Heliographia 0.1: el disco con los cuadros de la sesión](docs/captura.png)

## Qué hace (versión 0.1, en desarrollo)

- **Instrumentos.** Cada combinación óptica es un instrumento con su k: telescopio, cámara o celular, filtro y
  **banda** (luz blanca, continuo, H-alfa, Ca II K). Solo la luz blanca y el continuo dan número de Wolf. Lleva
  focal y píxel (de ahí la escala), tamaño del sensor, si la imagen sale espejada y la k, provisional hasta ajustarla.
- **Una observación = un instrumento.** Al importar, cada imagen se compara con el instrumento (tamaño del sensor y,
  en FITS, `FOCALLEN` y `XPIXSZ`). Si no coincide se rechaza: otro instrumento es otra observación.
- **Imágenes:** FITS de cualquier BITPIX (lector de Photometria), PNG, JPG y TIFF (GdkPixbuf) y BMP. Todo se pasa a
  luminancia, con la fila 1 abajo como en FITS.
- **Efeméride solar** calculada en el programa (Meeus, caps. 25 y 29): P, B0, L0, semidiámetro y rotación de
  Carrington. No hace falta internet.
- **Limbo con radio fijo.** Un cuadro suele mostrar solo un arco corto del limbo, y con eso el radio sale mal. Como el
  radio en píxeles se conoce (semidiámetro / escala), se ajusta solo el centro, con RANSAC para descartar manchas o
  fáculas en el borde. Con radio libre (disco entero, afocal) mide la escala real del instrumento y la guarda.
- **Apilar un video** (V): un SER, un AVI sin comprimir o una secuencia de imágenes (BMP, FITS, PNG, TIFF) se apila
  con el motor de [Planetographia](https://github.com/sculptor-astro-soft/planetographia), en modo superficie con
  puntos de alineado: cada zona del disco se alinea por separado y toma sus mejores cuadros. El punto de alineado se
  da en segundos de arco (50″ por omisión: 200 px con la SV205 a f/15, ~30 px con un celular afocal). El apilado
  entra como un cuadro más; el tamaño se controla con el del video. Se guarda también una versión realzada (W) con
  la pista de las wavelets «al límite» de Planetographia (o la prudente), solo para ver y marcar: el limbo y el
  conteo usan siempre el apilado sin realzar.
- **Cuadros sin limbo** se ubican a mano: en la vista Disco se arrastra su contorno, y las marcas hechas en él lo
  siguen.
- **Marcar manchas a mano** (M): clic umbra, Mayús+clic poro, clic derecho borra. Las marcas se guardan en
  coordenadas de disco, así una mancha marcada en un cuadro aparece en todos los que la ven y no se cuenta dos veces.
- **Grupos:** el próximo clic empieza un grupo nuevo (G), unir (U), renumerar de izquierda a derecha (R).
- **Conteo:** f = umbras + poros, g = grupos, R = k (10g + f), siempre a la vista.
- **Sello** (C): cierra la observación. Después solo se agregan notas (A), cada una con su fecha.
- **Fichas** con la miniatura del disco dibujado, agrupables por fecha, instrumento, banda o rotación de Carrington.
- **Una tecla por control.** F1 las lista.

## Instalar

| Sistema | Cómo |
|---|---|
| **Windows** 7, 8, 8.1, 10 y 11 | [**Bajar el instalador**](https://github.com/sculptor-astro-soft/heliographia/releases/download/windows/heliographia-win7-setup.exe) y abrirlo ([más abajo](#windows-7-8-81-10-y-11)) |
| **GNU/Linux**: Slackware, Debian, Ubuntu, Fedora… | [con la suite](#con-la-suite) (`./install.sh heliographia`) o [compilando](#gnulinux) |
| **BSD**: FreeBSD (y GhostBSD), NetBSD | [con la suite](#con-la-suite) o [compilando con `gmake`](#bsd) |

### Windows 7, 8, 8.1, 10 y 11

Windows 7 en adelante (7, 8, 8.1, 10 y 11), de 32 bits (anda también en los de 64). Se baja del release
[«windows»](https://github.com/sculptor-astro-soft/heliographia/releases/tag/windows), que se rearma solo con cada
cambio en `main`:

- **[heliographia-win7-setup.exe](https://github.com/sculptor-astro-soft/heliographia/releases/download/windows/heliographia-win7-setup.exe)**,
  el instalador: va a `Archivos de programa\Sculptor Observatorium\Heliographia`, con acceso en el menú Inicio
  (carpeta «Sculptor Observatorium») y, si se elige, en el escritorio. Pide permiso de administrador. Sale en el
  idioma de Windows (español, inglés, francés o portugués). Para actualizar, se instala encima.
- **[heliographia-win7-i686.zip](https://github.com/sculptor-astro-soft/heliographia/releases/download/windows/heliographia-win7-i686.zip)**,
  la versión portable: se descomprime en cualquier carpeta (también un pendrive) y se abre `bin\heliographia.exe`.
  No instala nada. `pruebas.cmd` corre las pruebas del núcleo.

Trae su propio GTK 2, no hace falta nada más. Tus archivos quedan en `%LOCALAPPDATA%\heliographia`.

Para armarlo desde Linux, con MinGW-w64: `windows/build-deps.sh` y `windows/make-app.sh heliographia` de
[observatorium](https://github.com/sculptor-astro-soft/observatorium) dan el zip, y
`tools/windows-installer.nsi` (NSIS, `makensis`) el instalador; los pasos están en `.github/workflows/windows.yml`.

Para instalar varias apps de una vez, el instalador de toda la suite (se eligen cuáles):
[**SculptorObservatorium-win7-setup.exe**](https://github.com/sculptor-astro-soft/observatorium/releases/download/windows/SculptorObservatorium-win7-setup.exe).

### Con la suite

Heliographia se puede instalar sola o junto con las demás apps con el instalador de
[Sculptor Observatorium](https://github.com/sculptor-astro-soft/observatorium):

```sh
git clone https://github.com/sculptor-astro-soft/observatorium.git
cd observatorium
./install.sh heliographia          # solo Heliographia; sin nombres, todas las apps
```

### Compilar desde el código

```sh
make            # el programa
make test       # las pruebas del núcleo, sin GTK
make asan       # las mismas con AddressSanitizer y UBSan
make install    # en /usr/local; PREFIX=/usr para /usr, DESTDIR para armar paquetes
```

Hace falta GTK 2.24 (con Cairo y Pango), gettext (`msgfmt`) y un compilador de C99.
No usa la red.

`tests/mksession DIR` genera una sesión sintética de tres cuadros FITS como los del refractor 80 mm f/15
con la SV205, para probar sin Sol.

**Si falta algo**, `make` lo avisa antes de compilar y dice qué paquete instalar. Para comprobarlo a mano:

```sh
pkg-config --modversion gtk+-2.0      # tiene que decir 2.24.x
msgfmt --version                      # viene con gettext
```

Las pruebas (`make test`) no necesitan GTK: alcanza con un compilador de C.

#### GNU/Linux

**Slackware 15.0** (también de 32 bits): en una instalación completa está todo.

**Debian y Ubuntu:** GTK 2 sigue en los repositorios (Debian 12 y 13, Ubuntu 22.04 y 24.04).

```sh
sudo apt install build-essential pkg-config libgtk2.0-dev gettext git
git clone https://github.com/sculptor-astro-soft/heliographia.git
cd heliographia
make
make test
sudo make install          # o ./heliographia sin instalar
```

**Fedora:** `sudo dnf install gcc make pkgconf-pkg-config gtk2-devel gettext git`

#### BSD

**FreeBSD** (y GhostBSD), con GNU make:

```sh
pkg install gtk2 pkgconf gettext-tools gmake git
git clone https://github.com/sculptor-astro-soft/heliographia.git
cd heliographia
gmake
gmake test
gmake install              # en /usr/local
```

**NetBSD**, con los paquetes de pkgsrc (`pkgin`) y GNU make. GTK y gettext quedan en `/usr/pkg`, y el
Makefile los busca ahí solo:

```sh
pkgin install gtk2+ pkg-config gettext-tools gmake git
git clone https://github.com/sculptor-astro-soft/heliographia.git
cd heliographia
gmake
gmake test
gmake install              # en /usr/local, como root (su, sudo o doas)
```

**OpenBSD y DragonFly:** lo mismo, con GTK 2 de sus paquetes (en OpenBSD, `pkg_add gtk+2 gettext-tools gmake git`) y
`gmake`.

### Desinstalar

```sh
./uninstall.sh                                   # desde el código fuente
/usr/local/share/heliographia/uninstall.sh   # sin el código: make install deja una copia
```

Borra **solo Heliographia**: el programa, sus datos, las traducciones, la entrada del menú, el ícono y la documentación.
Después **pregunta si se borran también tus archivos de Heliographia** (`~/.local/share/heliographia`, `~/.config/heliographia`,
`~/.cache/heliographia`); por omisión se conservan. Si hace falta, pide `sudo` solo; los archivos que borra son los del
usuario que lo llamó.

**Nunca toca lo que comparten todas las apps** (`~/.config/sculptor-astro-soft`: el idioma y el perfil del
observador). Eso se ofrece borrar solo al desinstalar la suite entera, con `observatorium/uninstall.sh`.

Busca solo dónde está instalada (si no, en `/usr/local`); para otro lugar, `--prefix`. Sin preguntas: `--purge` borra
también tus archivos y `--keep-data` los conserva; `--dry-run` muestra lo que borraría. `make uninstall` borra solo
lo instalado.

**En Windows**, desde «Agregar o quitar programas» (o «Programas y características»): borra el programa y los
accesos, y pregunta si se borran también tus archivos (`%LOCALAPPDATA%\heliographia`); por omisión se conservan.
Tampoco toca lo compartido (`%LOCALAPPDATA%\sculptor-astro-soft`). La versión portable se desinstala borrando su
carpeta.

## Uso

### Línea de comandos

```
heliographia --ephem "2026-12-01 13:45"
heliographia --limb sol-01.fits --radius 3904.6
heliographia --new --instrument refr80-sv205 --date "2026-12-01 13:45" --import sesion/*.fits
heliographia --obs 2026-12-01_1345_refr80-sv205 --import otro.fits
heliographia --obs 2026-12-01_1345_refr80-sv205 --video sol.ser --keep 50 --ap 50
heliographia --list
heliographia --show 2026-12-01_1345_refr80-sv205
heliographia --seal 2026-12-01_1345_refr80-sv205
```

`--data DIR` usa otra carpeta de datos; por defecto es `~/.local/share/heliographia`.

### Teclas

F1 las lista en la ventana. Las de una letra no actúan mientras se escribe.

| Tecla | Qué hace |
|---|---|
| N | observación nueva |
| I | importar imágenes de la sesión |
| V | apilar un video (SER, AVI o secuencia) y agregarlo como un cuadro |
| W | ver los apilados realzados o sin realzar |
| Tab / Mayús+Tab | cuadro siguiente / anterior |
| 1 / 2 | vista Cuadro / Disco |
| L / Mayús+L | buscar el limbo en el cuadro / en todos |
| M | modo marcar: clic umbra, Mayús+clic poro, clic derecho borra |
| G | el próximo clic empieza un grupo nuevo |
| U | unir el grupo elegido con otro |
| R | renumerar los grupos de izquierda a derecha |
| X / Supr | borrar la mancha seleccionada |
| C | sellar (cerrar) la observación |
| A | agregar una nota |
| + / − / 0 | acercar / alejar / encuadrar; la rueda también acerca |
| Esc | salir del modo marcar |
| F11 | pantalla completa |
| Ctrl+Q | salir |

## Datos y archivos

```
~/.local/share/heliographia/
  instruments.json
  observations/2026-12-01_1345_refr80-sv205/
    card.json        la tarjeta (formato wolfcounter-card, compatible con Wolf Counter)
    frames.json      los cuadros y su ubicación en el disco
    features.json    manchas (coordenadas de disco) y grupos
    thumb.png        miniatura de la ficha
    disk.png         disco dibujado (1024 px)
    cache/           miniaturas de los cuadros
    stacks/          los videos apilados: el apilado (FITS de 32 bits), su ruido y la versión realzada para ver
```

Lo que Wolf Counter no conoce va bajo `x_heliographia` en la tarjeta, y Android lo ignora.

El idioma se elige una vez para todas las apps de la suite y se guarda en `~/.config/sculptor-astro-soft/`.

## Hoja de ruta

- **0.1** — esta: varias imágenes, limbo, ubicación a mano, marcar manchas, g y f, ficha con miniatura, sello.
- **0.2** — detección automática (oscurecimiento al limbo, umbras, penumbras, poros), mosaico por manchas compartidas,
  lámina PDF, intercambio de tarjetas con Wolf Counter.
- **0.3** — orientación por video de deriva y coordenadas heliográficas (Stonyhurst y Carrington).
- **0.4** — datos oficiales (SILSO, NOAA, HMI), k personal por instrumento y gráficos.
- **0.5** — adelantada: videos SER, AVI (también YUV) y secuencias apilados como un cuadro más (motor de
  Planetographia, que sigue al Sol aunque cruce el campo y quita el polvo del sensor). Falta
  leer los videos comprimidos del celular (MP4, con `ffmpeg`).
- **0.6** — diagrama mariposa, mapas sinópticos, exportación a SILSO y AAVSO.

El diseño completo está en [docs/DISENO.md](docs/DISENO.md).

## Créditos

- Efeméride solar (P, B0, L0, semidiámetro, rotación de Carrington): J. Meeus, *Astronomical Algorithms*, 2.ª ed.,
  caps. 25 y 29.
- Fuentes de la presentación: Marcellus SC y EB Garamond (SIL Open Font License, en `data/fonts`).
- Módulos comunes de la familia (iguales en todas las apps): `splash` (la presentación), `i18n` (los idiomas),
  `app_icon` (el ícono) y `sculptor_icons` (la barra de herramientas).
- `core/header`, `image`, `fits`, `bmp`, `load`, `stats` y `stretch` vienen de Photometria, y `core/json` de Uranographia.
- `core/video`, `stack`, `surface`, `fft` y `enhance` (el motor de apilado) vienen de Planetographia, copiados tal
  cual: las mejoras se hacen allá y se vuelven a copiar.

## Autor

**MSc. Santiago Roland**, astrónomo, [Sculptor Astro Soft](https://sculptor-astro.net).

Para el desarrollo de esta aplicación se utilizó la asistencia de herramientas de inteligencia artificial.

## Licencia

GNU General Public License, versión 3 o posterior (ver [`LICENSE`](LICENSE)). © 2026 Santiago Roland, Sculptor Astro Soft.
