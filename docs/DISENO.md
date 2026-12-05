# Heliographia — diseño (propuesta inicial del 1-dic-2026, con las decisiones posteriores)

App de escritorio de Sculptor Astro Soft para observar manchas solares, contar el número de Wolf y seguir la actividad solar. Cuarta de la familia de escritorio (Uranographia, Astrographia, Photometria) y hermana de **Wolf Counter** (wolfcounter-android).

## 1. Nombre

**Heliographia** — se confirma.
- Sigue la serie *‑graphia* (Urano‑, Astro‑, Photo‑metria); se entiende sola: "descripción/dibujo del Sol".
- Guiño doble: la *héliographie* de Niépce fue el primer proceso fotográfico, y "dibujar el Sol" es exactamente lo que hace la app (reconstruye el disco como un dibujo de proyección).
- **Rosa Ursina** (Scheiner, 1626–30) es un homenaje precioso pero rompe la serie y no dice qué hace. Propuesta: usarlo como nombre de la **lámina PDF** ("lámina Rosa Ursina") o del estilo de dibujo del disco.
- **Maculae** queda corto y suena a dermatología.
- Repo: `sculptor-astro-soft/heliographia`. Datos en `~/.local/share/heliographia/`.

## 2. Números del equipo (orientan el diseño)

Refractor 80 mm f/15 (1200 mm) + SV205 (píxel 1.45 µm):
- Escala: 206.265 × 1.45 / 1200 ≈ **0.249″/px**.
- Disco solar (~1950″ en dic/ene, ~1890″ en julio): **~7600–7800 px de diámetro**.
- Cuadro (si es el sensor de 8 Mpx, 3264×2448): ~13.5′×10′. Cubrir todo el disco pide ≥6 cuadros; con superposición, 9–12. En la práctica: solo las zonas con actividad + algún cuadro con limbo.
- Consecuencia: **nunca se arma el disco a resolución completa** (sería ~60 Mpx × float = 240 MB). Se trabaja cuadro por cuadro (uno en memoria por vez, ~32 MB en float) y el disco reconstruido se *dibuja* a 1024–2048 px desde la lista de detecciones.
- Rotación solar durante la sesión: ~0.55°/h → en el centro del disco ~9″/h ≈ **35–40 px/h**. Para no contar dos veces, las detecciones se llevan a una **hora de referencia** con rotación diferencial antes de deduplicar.

## 3. Ideas de diseño clave

### 3.1 Dos capas de coordenadas
1. **Coordenadas de disco** (esfera vista por el observador, con centro y radio conocidos pero orientación arbitraria). Alcanzan para ubicar cuadros, deduplicar, medir distancias angulares sobre la esfera, agrupar, contar g y f y calcular áreas corregidas por escorzo. **No dependen del ecuador.**
2. **Coordenadas heliográficas** (Stonyhurst B, L−L0; Carrington L) — solo cuando la orientación está resuelta (ángulo de posición de la cámara + paridad + P, B0, L0).

Así el problema abierto del ecuador **no bloquea** el conteo: R sale desde la versión 0.1. Lo que sí necesita orientación: latitudes, Carrington, mariposa, cruce con NOAA, hemisferios N/S para SILSO, y la extensión E‑O para McIntosh.

### 3.2 Limbo con radio fijo
Un cuadro que muestra solo un arco corto de limbo deja el radio muy mal determinado. Como el semidiámetro aparente sale de la efeméride y la escala de placa del instrumento, se ajusta **solo el centro (2 parámetros) con R fijo**: mucho más robusto. La escala se refina con los cuadros que muestran arcos largos (o un cuadro de disco entero con reductor/otro equipo).
- Puntos de limbo: máximo del gradiente radial (punto de inflexión del perfil, que el oscurecimiento al limbo suaviza), sub‑píxel.
- RANSAC para descartar manchas o fáculas pegadas al limbo.

### 3.3 Cuadros sin limbo
Se ubican por las manchas que comparten con cuadros ya ubicados: traslación + rotación pequeña (escala igual, mismo instrumento). Reusa el alineado por estrellas de Astrographia/Photometria tratando los centroides de umbras como "estrellas". Si no comparten nada: colocación manual arrastrando el contorno del cuadro sobre el disco.

### 3.4 Paridad
Con diagonal la imagen sale espejada; sin diagonal, solo rotada 180°. El instrumento lleva un flag `mirror`; sin él, Este y Oeste salen al revés.

### 3.5 Un instrumento por observación (decisión del 1-dic-2026)
Una observación usa **un solo instrumental**. Si en el mismo día se usan dos instrumentos, son **dos observaciones** con estimaciones de Wolf distintas y con constantes k distintas; sus imágenes **no se mezclan**.
- El instrumento se elige al crear la observación y no se cambia después.
- Al importar, se compara cada imagen con el instrumento: tamaño del sensor y, en FITS, `INSTRUME`, `FOCALLEN` y `XPIXSZ`. Si no coincide, la imagen se rechaza con un aviso. No se acepta "igual".
- Las observaciones del mismo día con distinto instrumento pueden verse juntas en las fichas (agrupadas por fecha), pero cada una tiene su g, su f, su k y su R.

### 3.5b Banda de observación (decisión del 1-dic-2026)
El filtro es parte de la combinación óptica: "Refractor 80 + SV205 + AstroSolar" y "Refractor 80 + SV205 + AstroSolar + Continuum" son instrumentos distintos, cada uno con su k. Cada instrumento lleva una **banda**, que funciona como clasificador (tag) de las observaciones:
- `blanca` (luz blanca, filtro atenuador de banda ancha) y `continuo` (p. ej. Baader Solar Continuum, ~540 nm): **fotosfera**. Son las únicas que entran en el número de Wolf. Es el caso de inicio.
- `halpha`, `cak`: **cromosfera**. Más adelante; se guardan y se ven, pero no dan R ni entran en la k ni en la comparación con SILSO. Si algún día se agregan, serán otros objetos (filamentos, fáculas cromosféricas, prominencias).
- Lo que depende de la banda: el radio del limbo (fotosfera = 959.63″/r; el limbo cromosférico se ve unos segundos de arco más grande, a medir), los coeficientes de oscurecimiento al limbo (más fuerte cuanto más azul) y los umbrales de detección por defecto.
- En las fichas y en los gráficos se puede agrupar y filtrar por banda.

### 3.6 Orientación por deriva con un video externo (decisión del 1-dic-2026)
Candidato principal para el ecuador: un **video de deriva** grabado aparte (seguimiento apagado), con la cámara en la misma posición que en la sesión. Puede ser un SER de la SV205 o un video del celular por **proyección afocal en el ocular**, como en Wolf Counter.
- El programa sigue el limbo o las manchas cuadro a cuadro; la dirección del movimiento es la línea Este-Oeste celeste (el Sol deriva hacia el Oeste). Con la paridad del instrumento y el ángulo P de la efeméride sale el eje solar.
- Velocidad: ~15″/s × cos δ; en diciembre (δ ≈ −22°) son ~14″/s ≈ **55 px/s** con la SV205 a foco primario. Alcanza con un clip de 5–10 s.
- Condición: la cámara no debe girarse entre el video de deriva y las imágenes de la sesión. Si se gira, hace falta otro video de deriva.
- En video afocal la escala no se conoce de antemano: el limbo se ajusta con **radio libre**, o se toma el radio de un cuadro de disco entero. Para la dirección de la deriva la escala no importa.
- Lectura de video: SER nativo; MP4 y otros formatos de celular con **ffmpeg externo** (como curl/wget), que entrega los cuadros por un pipe sin cargar el video entero en memoria.

### 3.7 Efeméride local
P, B0, L0, semidiámetro y número de rotación de Carrington se calculan en el programa (Meeus, *Astronomical Algorithms* cap. 29), sin descargar nada. El módulo de tiempos (UT, JD) se comparte con Astrographia.
- **Semidiámetro**: 959.63″ / r, con r = distancia Tierra–Sol en UA según la teoría solar de Meeus. Error muy por debajo de 0.1″ (≈ 0.4 px con la SV205); varía entre ~975.5″ (perihelio, principios de enero) y ~944″ (afelio, principios de julio). No hace falta internet; JPL Horizons daría lo mismo.
- **El Sol como calibrador de escala**: el diámetro en segundos de arco es exacto; lo incierto es la escala del instrumento (focal nominal ±1–2 %). Con cuadros de arco largo o de disco entero se mide el radio en píxeles y sale la escala real (″/px), que se guarda en el instrumento y después se usa para el ajuste con radio fijo. En afocal (escala desconocida o variable con el enfoque) la escala se mide en cada sesión.

## 4. Estructura de los datos

```
~/.local/share/heliographia/
  instruments.json          instrumentos (recurso compartido, como en Wolf Counter)
  observers.json            observador(es) y k por instrumento
  observations/
    2026-12-01_1345_a3f9/   una carpeta por observación
      card.json             la tarjeta (compatible Wolf Counter) + extensiones de escritorio
      frames.json           los cuadros y su ubicación en el disco
      features.json         manchas y grupos
      disk.png              disco reconstruido (1024–2048 px)
      thumb.png             miniatura para la ficha (~128 px)
      frames/               originales (copiados o enlazados, a elección)
      official/             silso.txt, noaa_srs.txt, hmi.jpg (miniatura de comparación)
      seal                  sello (al cerrar)
  cache/
    silso/                  serie diaria SILSO (V2.0) y EISN provisional
    noaa/                   SRS diarios
    hmi/                    imágenes de comparación
```

Sin base de datos: un índice `index.json` reconstruible recorriendo las carpetas (igual que los mapas de Uranographia).

### 4.1 card.json (la tarjeta)
```json
{
  "format": "wolfcounter-card", "version": 1,
  "id": "a3f9…", "observer": "…", "observer_original": "…",
  "date_ut": "2026-12-01T13:45:00Z", "duration_min": 40,
  "instrument": "refractor-80-f15-sv205",
  "seeing": 3, "transparency": 4, "method": "projection|imaging|visual",
  "g": 7, "f": 31, "k": 0.82, "R": 82.8,
  "hemispheres": { "gN": 3, "fN": 12, "gS": 4, "fS": 19 },
  "official": { "silso_daily": 95, "silso_provisional": true, "noaa_regions": 8 },
  "note": "…",
  "sealed": "2026-12-01T15:10:00Z", "seal": "sha256:…",
  "x_heliographia": { "frames": 9, "oriented": false, "ref_time_ut": "…" }
}
```
- Lo que Android no conoce va bajo `x_heliographia` y Android lo ignora; al volver se conserva.
- **Sello = cierre de la observación** (decisión del 1-dic-2026, igual que en Bitácora y Wolf Counter): finaliza la sesión para que no quede abierta. Después del sello la observación (imágenes, manchas, grupos, g, f, R) queda cerrada, pero **se pueden agregar notas adicionales**, cada una con su fecha, en `notes_after`, fuera de lo sellado. Opcional, a definir en común con las apps Android: guardar un SHA‑256 de lo sellado para detectar cambios hechos por fuera de la app.
- `hemispheres` queda vacío mientras `oriented` sea false.

### 4.2 frames.json
Por cuadro: archivo, tipo (FITS/PNG/JPG/TIFF/SER‑apilado), hora UT, exposición, tamaño; `placement`: `limb` | `spots` | `manual` | `none`; centro del disco en el cuadro (cx, cy), radio usado, residuo del ajuste, número de puntos de limbo; rotación respecto del cuadro de referencia; calidad (nitidez) y si entra en el conteo.

### 4.3 features.json
- **Manchas**: id, tipo (`umbra` | `penumbra` | `pore`), posición en la esfera de disco (vector 3D unitario o ρ/θ), heliográficas si hay orientación, área en px y en **MSH** (millonésimas de hemisferio, corregida por μ = cos θ), cuadros donde aparece (para trazar la deduplicación), origen (`auto` | `manual`), grupo.
- **Grupos**: id, manchas, f del grupo, clase Zúrich (A–J) y McIntosh (Zpc), región NOAA asociada, notas.

## 5. Ventana

```
+----------------------------------------------------------------------------------+
| Archivo  Observación  Cuadros  Disco  Grupos  Histórico  Ver  Ayuda              |
+-------------------+------------------------------------------+-------------------+
| [Fichas][Cuadros] |                                          | Imagen            |
|                   |                                          |  brillo/contraste |
| ▾ diciembre 2026  |                                          |  oscurecimiento   |
|  ☉ 01‑dic 13:45 🔒 |            vista central                 |  umbrales U/P/poro|
|    R 83  g7 f31   |   Cuadro | Disco | Comparación           | ----------------- |
|  ☉ 28‑nov 14:10   |                                          | Grupos            |
|    R 71  g6 f11   |                                          |  1  D   12  N‑12° |
| ▸ noviembre 2026  |                                          |  2  H    1  …     |
|                   |                                          |  ...              |
|                   |                                          | g 7  f 31  R 82.8 |
+-------------------+------------------------------------------+-------------------+
| Grupo 1 · Dkc · 12 manchas · 240 MSH · (si orientado) S12 L0+23 · NOAA 14xxx     |
+----------------------------------------------------------------------------------+
```

**Izquierda**, dos pestañas:
- **Fichas**: observaciones con miniatura del disco reconstruido, R/g/f, candado si está sellada. Agrupables por fecha (año/mes), instrumento, rotación de Carrington, ciclo, sellada/abierta.
- **Cuadros** de la observación abierta: miniatura de cada imagen con su estado (✓ limbo, ⇄ por manchas, ✋ manual, ? sin ubicar) y casilla "usar".

**Centro**, tres vistas:
- **Cuadro**: una imagen con el arco de limbo ajustado, el círculo completo extrapolado, las detecciones y los contornos de los cuadros vecinos que se superponen.
- **Disco**: el disco reconstruido (dibujo tipo proyección) con los contornos de todos los cuadros; huecos sin cubrir sombreados (avisa si quedó zona del disco sin mirar). Grilla de disco, o Stonyhurst/Carrington cuando hay orientación.
- **Comparación**: disco propio al lado de la imagen del día (HMI) y regiones NOAA superpuestas.

**Derecha**: controles de imagen y detección arriba; lista de grupos abajo (clic selecciona en la vista), totales g, f, R siempre visibles.

**Abajo**: información del grupo o mancha seleccionada.

**Histórico**: ventana aparte (o vista central) con los gráficos; no compite con la de la observación.

### Teclas (F1 las lista)
`N` nueva observación · `I` importar imágenes · `Tab`/`⇧Tab` cuadro siguiente/anterior · `1` `2` `3` vistas Cuadro/Disco/Comparación · `L` buscar limbo · `D` detectar · `M` marcar mancha (clic) · `X` quitar · `G` nuevo grupo con la selección · `U` unir grupos · `S` separar · `K` calcular k · `H` histórico · `C` sellar (cerrar) · `P` lámina PDF · `F11` pantalla completa. Las de una letra no actúan mientras se escribe.

### Línea de comandos
```
heliographia --new --instrument refr80 --date 2026-12-01T13:45 --import cuadros/*.fits \
             --limb --detect --count --pdf obs.pdf
heliographia --fetch silso,noaa,hmi --date 2026-12-01
heliographia --export-csv historico.csv   --k   --list
heliographia --import-card tarjeta.wolfcard
```

## 6. Detección y conteo (v0.2 en adelante)
- **Oscurecimiento al limbo**: ajuste del perfil radial del Sol quieto por cuadro, I(μ)/I₀ = 1 − u(1−μ) − v(1−μ²), y se normaliza. Los umbrales quedan relativos al Sol quieto local.
- **Umbrales de partida** (editables, por instrumento): umbra < ~0.5–0.6 I_quieto, penumbra < ~0.85–0.9; poro = región oscura sin penumbra por encima de un área mínima en segundos de arco (para no contar ruido o seeing).
- **Deduplicación**: después de llevar cada detección a la esfera y a la hora de referencia, se fusionan las que caen a menos de una tolerancia angular (unos pocos segundos de arco, ajustable); la de mejor cuadro (mayor nitidez) gana.
- **Agrupamiento**: enlace simple por distancia sobre la esfera (umbral inicial ~10–15° heliográficos, ajustable), siempre editable a mano.
- **Conteo** (convención SILSO): g = número de grupos, incluidas manchas aisladas y poros sueltos; f = cada umbra individual (varias umbras dentro de una penumbra común cuentan cada una), y cada poro cuenta como mancha. R = k(10g + f).
- **Clasificación**: Zúrich y McIntosh propuestas a partir del área, la extensión y la presencia de penumbra; el usuario confirma. McIntosh necesita orientación (extensión E‑O).

## 7. Histórico y comparación
- **SILSO**: serie diaria total V2.0 y, para los días recientes, el EISN provisional (la serie definitiva se publica con demora). Se marca en la tarjeta si el dato oficial era provisional y se actualiza solo.
- **Ojo con la escala**: la serie V2.0 (desde 2015) ya no aplica el factor 0.6 de Zúrich, así que una k calculada contra V2.0 no es comparable con las k clásicas (contra V1). Se guarda contra cuál se calculó; Wolf Counter debe usar la misma.
- **NOAA SWPC**: SRS diario (texto) y/o el JSON de regiones; se asocian por posición cuando hay orientación.
- **Comparación visual**: HMI continuo del día como miniatura (de la API de Helioviewer o del archivo del SDO; las URLs se verifican al implementar).
- **k personal**: k = Σ R_oficial / Σ(10g + f) en una ventana móvil (p. ej. 3, 6, 12 meses), con la dispersión; gráfico de su evolución. Una k por par observador‑instrumento (p. ej. "Refractor 80 f/15 + SV205" y "Refractor 80 + ocular + celular afocal" son instrumentos distintos).
- **k se ajusta después de varias observaciones** (decisión del 1-dic-2026): mientras no haya suficientes (umbral configurable, p. ej. 10–20 días), la k es provisional (=1 o la fijada a mano) y se marca así en la tarjeta y en los gráficos. Las tarjetas guardan g y f crudos; R se recalcula con la k vigente, y la tarjeta sellada conserva además la k que se usó al sellar.
- **Un color por instrumento** (decisión del 1-dic-2026): en todos los gráficos cada combinación óptica es una serie con su color y símbolo, más la serie oficial; leyenda con el nombre del instrumento y su k (y si es provisional). Se pueden mostrar u ocultar series.
- **Gráficos** (Cairo, mismo estilo sobrio): R propio vs oficial en el tiempo, dispersión R propio vs oficial con la recta, k vs tiempo, promedio mensual y suavizado de 13 meses sobre el ciclo; más adelante mariposa y mapas sinópticos por rotación de Carrington.
- **Exportar**: lámina PDF de la observación (disco dibujado, tabla de grupos, R, comparación, sello), CSV del histórico, y formatos para SILSO (incluye conteos por hemisferio → requiere orientación) y AAVSO Solar (formato a investigar cuando llegue esa versión).

## 8. Hoja de ruta

**0.1 — mínima útil**
- Observación nueva (fecha/hora UT, instrumento con escala y paridad); importar varias imágenes FITS, PNG, JPG, TIFF (PNG/JPG/TIFF de 8 bits por GdkPixbuf; FITS con el lector de Photometria).
- Efeméride local (semidiámetro, P, B0, L0, rotación de Carrington).
- Limbo: ajuste de centro con radio fijo + RANSAC; cuadros sin limbo colocados a mano sobre el disco.
- Marcar manchas a mano con clic (umbra/penumbra/poro), convertidas a coordenadas de disco; aviso si el clic cae sobre una mancha ya marcada desde otro cuadro.
- Grupos a mano; g, f y R con k fija del instrumento.
- Disco reconstruido dibujado y ficha con miniatura; guardar/abrir; panel de fichas agrupado por fecha.

**0.2 — detección y mosaico**
- Corrección del oscurecimiento al limbo, detección automática de umbras/penumbras/poros, áreas en MSH.
- Ubicación automática de cuadros sin limbo por manchas compartidas; deduplicación automática con rotación diferencial.
- Agrupamiento automático editable (unir/separar).
- Sello, lámina PDF, intercambio de tarjetas con Wolf Counter.

**0.3 — orientación y coordenadas heliográficas**
- Orientación por **video de deriva** externo (SER, o MP4 de celular afocal por ffmpeg externo); como respaldo, ángulo conocido de la cámara + P o ajuste con las regiones NOAA del día.
- Grilla Stonyhurst/Carrington, latitudes, hemisferios N/S, asistencia Zúrich/McIntosh.

**0.4 — datos oficiales e histórico**
- Descarga SILSO/NOAA/HMI con curl/wget y caché; comparación en la tarjeta.
- k personal y su evolución; gráficos R vs oficial, correlación, ciclo.
- Ventana Histórico; CSV.

**0.5 — videos para el conteo** (adelantada en dic-2026)
- Hecho: SER, AVI sin comprimir y secuencias apilados con el motor de Planetographia (`core/video`, `stack`, `surface`, `fft`, `enhance`, copiados tal cual; el pegamento es `core/solarstack`). Modo superficie con puntos de alineado en segundos de arco (50″), el mejor 50 % por celda, un plano. El apilado se da vuelta a la convención de Heliographia (fila 0 abajo), se guarda en `stacks/` de la observación (apilado, ruido pares/impares y una versión realzada con la pista «al límite» de Planetographia, o la prudente, solo para ver) y entra como un cuadro más: el sensor se controla con el tamaño del video. El limbo y el conteo usan el apilado sin realzar.
- Motor actualizado (4-dic-2026, Planetographia PR #5): AVI YUV sin comprimir (UYVY, YUY2, I420, YV12), cuadros
  grabados pasado el final del RIFF (el video en luz blanca del usuario declaraba 145 de 571 y AutoStakkert y
  RegiStax no lo abren), Sol que cruza el campo sin seguimiento y se recentra a mano (corrimiento global de la
  imagen entera reducida; lienzo en la mediana de las posiciones), polvo del sensor medido y dividido (si no, el
  polvo atrae el alineado a «corrimiento cero»), brillo igualado por cuadro. Con ese video: 571 cuadros apilados,
  sin polvo, ~9 min con el realce.
- Limbo con luz difusa (corregido en dic-2026): el video en luz blanca (SharpCap UYVY, cielo en ~25 sobre 255)
  no daba limbo porque `scan_line` pedía cielo < 15 % del disco junto al cruce, y con el oscurecimiento al limbo y
  la luz difusa ahí hay ~40 %. Ahora el nivel del cielo sale de los píxeles del borde del cuadro, el umbral grueso
  queda cerca del cielo (15 % del escalón) y la posición es el **punto de inflexión** del perfil (máximo de la
  derivada suavizada), que no depende de los niveles. Una umbra que toca el borde del cuadro no pasa por limbo
  porque su arco es corto: se pide una cuerda de al menos 3 % del radio. Prueba sintética con aureola, u = 0,8 y
  seeing de ~3 px: centro con error < 1 px para cielo en 25, 50 y 80 sobre 255.
- Prueba con un video real del usuario (4-dic-2026): Sol en Baader Continuum, refractor 80 mm f/15 + SV205 a foco
  primario, 609 BMP de 3264 × 2160 en color, sin seguimiento, con el limbo en una esquina. El detector anterior no
  encontraba el limbo en ningún cuadro; el nuevo, sí: rms ~2 px en un cuadro suelto (arco de 9–10°) y 0,57 px sobre
  el apilado de los 609 (7,9 min en 2 núcleos). El realce para ver pasa por omisión a la pista «al límite» de
  Planetographia: la prudente apenas afila la penumbra.
- Segunda prueba real (4-dic-2026): luz blanca, mismo refractor + Celestron NexImage 5 (0,39″/px), 63 BMP de
  2592 × 1944, sin seguimiento (el Sol cruza ~900 px), con mucho polvo en el sensor. Detector anterior: sin limbo;
  nuevo: limbo en todos los cuadros probados (arcos de 40–64°). Apilado en 44 s: **el polvo desaparece** (en un cuadro
  suelto los puntitos parecen poros y se contarían), limbo con rms 1,4 px, escala medida 0,388″/px. El radio libre
  de un cuadro suelto varía ±2,6 % aun con 60° de arco (seeing): el aviso de «radio libre poco confiable» pasa de
  60° a 90°, como el botón de calibrar la escala.
- Falta: videos comprimidos del celular (MP4) con `ffmpeg` externo.

**0.6 — ciencia**
- Diagrama mariposa y mapas sinópticos por rotación de Carrington con los datos propios; seguimiento de grupos entre días.
- Exportación a SILSO / AAVSO Solar.

**1.0** — estable, manual, ejemplos de sesión.

## 9. Descripción para GitHub

EN (como las demás):
> Sunspot observing and Wolf number counting for amateurs and students. Multi-frame solar sessions placed on the disk by limb fitting, spot and group counting with personal k, sealed observation cards (Wolf Counter compatible) and comparison with SILSO and NOAA. C + GTK2, GPL v3.

Lema para la presentación al iniciar (como "Old-school star charts for observing"): **"Sunspots, drawn and counted"**.

ES:
> Observación de manchas solares y conteo del número de Wolf para aficionados y estudiantes: sesiones de varias imágenes ubicadas sobre el disco, conteo de manchas y grupos con k personal, tarjetas selladas compatibles con Wolf Counter y comparación con SILSO y NOAA. C + GTK2, GPL v3.

## 10. Pendientes a decidir
- Orientación: deriva con video externo como método principal (decidido); falta definir los respaldos.
- Si el sello guarda además un hash de lo sellado, en común con Bitácora y Wolf Counter.
- ¿Copiar originales a la observación o solo enlazarlos? (disco vs portabilidad de la tarjeta).
- Escala de k: contra SILSO V2.0 (propuesta) y cómo mostrarla en Wolf Counter.
