# Files development notes

## dónde está el código

La aplicación `pulsar-files` que se instala en Pulsar OS vive en
`pulsar-files/overlay/applications/pulsar-files/` (C++ sobre el framework Mayonnaise de Forma).

No confundir con el submódulo `nautilus/` de la raíz: ese árbol es el fork de
GNOME Files y **no** es la app que se empaqueta como `pulsar-files`. El script
`pulsar-files/prepare-assets.sh` clona Forma en una versión fijada, copia encima el
directorio `pulsar-files/overlay/` y compila el objetivo `pulsar-files`.

Puntos de entrada relacionados con este repo:

- `overlay/applications/pulsar-files/main.cpp`: ventana principal, navegación,
  barra lateral, menú contextual y modo selector de archivos (`--choose-*`).
- `overlay/applications/pulsar-files/portal/pulsar-pulsar-files-portal`: backend D-Bus del
  portal `org.freedesktop.impl.portal.FileChooser`; lanza `/usr/bin/pulsar-files`
  con `--choose-file`, `--choose-folder` o `--save-file`.
- `overlay/applications/pulsar-files/file_model.*`: listado de directorios,
  metadatos, volúmenes y nubes (`~/Cloud`, GVfs).
- `pulsaros-cloud/usr/bin/pulsar-cloud`: helper rclone que monta, desmonta y
  elimina cuentas (`unmount`, `remove`).

## compilación local

```sh
cp -rf pulsar-files/overlay/* /tmp/opencode/forma/
cmake -S /tmp/opencode/forma -B /tmp/opencode/build \
  -DCMAKE_BUILD_TYPE=Release -DMAYONNAISE_BUILD_APPS=ON \
  -DMAYONNAISE_BUILD_TESTS=OFF -DMAYONNAISE_USE_SYSTEM_DEPS=ON \
  -DCMAKE_EXE_LINKER_FLAGS="-Wl,--allow-shlib-undefined" -Wno-dev
cmake --build /tmp/opencode/build --target pulsar-files -j4
```

## preview: audio y PDF (pruebas)

- Quick Look (`panels.cpp`) abre con `uikit::MediaPlayer` cualquier fichero de `FileKind::Audio` (y los
  vídeos sin imagen, p. ej. `.mp4`/`.webm` solo audio). Etiquetas y carátula salen de `probeMedia()`
  (`file_model.cpp`, libavformat con límites de 1 MB / 1 s / 2,5 s). Ficheros sin extensión conocida se
  clasifican con `sniffMediaKind()` (lee 16 KB; solo abre el contenedor si podría llevar vídeo).
- La columna de vista previa (`PreviewPaneView`, modo Columnas) muestra carátula, etiquetas y un mini
  reproductor para audio.
- El scroll del PDF usa `uikit::ScrollPhysics` como `ScrollView`: una muesca de rueda = 40 pt (la
  ventana ya convierte las muescas), el touchpad sigue al dedo y tiene inercia. No añadir multiplicadores
  propios en `onScroll`.
- Pruebas por captura: `UIKIT_DEMO="select:<nombre>,quicklook"` (o `columns,select:<nombre>`) +
  `UIKIT_SCREENSHOT=...`. Hook solo de pruebas: `FINDER_TEST_WHEEL=<n>` envía n muescas de rueda al
  preview PDF abierto y escribe en stderr `FINDER_TEST wheel notches=... moved=... px`.
  `FINDER_TEST_EXTRACT=1` pulsa «Extraer» solo en el preview de un archivo comprimido.
- Quick Look: GIF/WebP/APNG animados se decodifican con FFmpeg (`animated_image.cpp`, tope ~192 MB, resize a
  960 px) y se reproducen sobre un único `ImageData`; los archivos comprimidos se listan y extraen con libarchive
  (`archive_preview.cpp`, nombres sin flag UTF-8 se leen como CP437); todas las previews asíncronas muestran el
  spinner de `spinner.cpp` mientras cargan.
