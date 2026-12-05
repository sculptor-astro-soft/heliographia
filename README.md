# Heliographia

**Heliographia** sirve para observar manchas solares y contar el número de Wolf en el escritorio Unix. Una
observación no es una sola imagen sino **varias**: con un refractor de focal larga el disco solar no entra en un
cuadro, así que la sesión son varios cuadros que cubren las zonas con manchas. El programa ubica cada cuadro sobre el
disco, junta las marcas de todos sin contar dos veces lo que aparece en zonas superpuestas, y calcula
R = k (10g + f).

Es parte de [Sculptor Astro Soft](https://github.com/sculptor-astro-soft), junto con
[Uranographia](https://github.com/sculptor-astro-soft/uranographia),
[Photometria](https://github.com/sculptor-astro-soft/photometria) y
[Astrographia](https://github.com/sculptor-astro-soft/astrographia), y es la hermana de escritorio de Wolf Counter
(Android): las observaciones son las mismas tarjetas, con el mismo sello. El nombre recuerda la *héliographie* de
Niépce, y también lo que hace el programa: dibujar el Sol.

Está escrita en C con GTK2 y Cairo, sin otras dependencias. Compila en Slackware 15.0 (GTK 2.24) y en cualquier Linux
o BSD que tenga GTK 2.24. Es liviana: tiene en memoria un solo cuadro por vez.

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
  siguen. (La ubicación automática por manchas compartidas llega en la 0.2.)
- **Marcar manchas a mano** (M): clic umbra, Mayús+clic poro, clic derecho borra. Las marcas se guardan en
  coordenadas de disco, así una mancha marcada en un cuadro aparece en todos los que la ven y no se cuenta dos veces.
- **Grupos:** el próximo clic empieza un grupo nuevo (G), unir (U), renumerar de izquierda a derecha (R).
- **Conteo:** f = umbras + poros, g = grupos, R = k (10g + f), siempre a la vista.
- **Sello** (C): cierra la observación. Después solo se agregan notas (A), cada una con su fecha.
- **Fichas** con la miniatura del disco dibujado, agrupables por fecha, instrumento, banda o rotación de Carrington.
- **Una tecla por control.** F1 las lista.

## Línea de comandos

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

## Datos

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
```

Lo que Wolf Counter no conoce va bajo `x_heliographia` en la tarjeta, y Android lo ignora.

## Compilar

```
make            # programa
make test       # pruebas del núcleo, sin GTK
make asan       # pruebas con AddressSanitizer y UBSan
make install    # PREFIX=/usr/local
```

`tests/mksession DIR` genera una sesión sintética de tres cuadros FITS como los del refractor 80 mm f/15 con la
SV205, para probar sin Sol.

### Debian y Ubuntu

GTK 2 sigue en los repositorios (Debian 12 y 13, Ubuntu 22.04 y 24.04). Hacen falta el compilador, `pkg-config`,
los archivos de desarrollo de GTK 2 (que traen también los de GLib, Cairo, Pango y Fontconfig) y `gettext`, que
compila las traducciones:

```sh
sudo apt install build-essential pkg-config libgtk2.0-dev gettext git
git clone https://github.com/sculptor-astro-soft/heliographia.git
cd heliographia
make
make test
sudo make install          # o ./heliographia sin instalar
```

No usa la red: no hace falta `curl`.

Si falta algo, `make` lo avisa antes de compilar y dice qué paquete instalar. Para comprobarlo a mano:

```sh
pkg-config --modversion gtk+-2.0      # tiene que decir 2.24.x
msgfmt --version                      # viene con gettext
```

Las pruebas (`make test`) no necesitan GTK: alcanza con `build-essential`.

En Fedora: `sudo dnf install gcc make pkgconf-pkg-config gtk2-devel gettext`.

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

## Licencia

GPL v3 o posterior. `core/header`, `image`, `fits`, `bmp`, `load`, `stats` y `stretch` vienen de Photometria,
`core/json` de Uranographia, y `core/video`, `stack`, `surface`, `fft` y `enhance` (el motor de apilado) de
Planetographia, copiados tal cual: las mejoras se hacen allá y se vuelven a copiar (mismos autores, misma licencia).
