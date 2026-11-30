# Finder development notes

## dónde está el código

La aplicación `finder` que se instala en Pulsar OS vive en
`finder/overlay/applications/finder/` (C++ sobre el framework Mayonnaise de Forma).

No confundir con el submódulo `nautilus/` de la raíz: ese árbol es el fork de
GNOME Files y **no** es la app que se empaqueta como `finder`. El script
`finder/prepare-assets.sh` clona Forma en una versión fijada, copia encima el
directorio `finder/overlay/` y compila el objetivo `finder`.

Puntos de entrada relacionados con este repo:

- `overlay/applications/finder/main.cpp`: ventana principal, navegación,
  barra lateral, menú contextual y modo selector de archivos (`--choose-*`).
- `overlay/applications/finder/portal/pulsar-finder-portal`: backend D-Bus del
  portal `org.freedesktop.impl.portal.FileChooser`; lanza `/usr/bin/finder`
  con `--choose-file`, `--choose-folder` o `--save-file`.
- `overlay/applications/finder/file_model.*`: listado de directorios,
  metadatos, volúmenes y nubes (`~/Cloud`, GVfs).
- `pulsaros-cloud/usr/bin/pulsar-cloud`: helper rclone que monta, desmonta y
  elimina cuentas (`unmount`, `remove`).

## compilación local

```sh
cp -rf finder/overlay/* /tmp/opencode/forma/
cmake -S /tmp/opencode/forma -B /tmp/opencode/build \
  -DCMAKE_BUILD_TYPE=Release -DMAYONNAISE_BUILD_APPS=ON \
  -DMAYONNAISE_BUILD_TESTS=OFF -DMAYONNAISE_USE_SYSTEM_DEPS=ON \
  -DCMAKE_EXE_LINKER_FLAGS="-Wl,--allow-shlib-undefined" -Wno-dev
cmake --build /tmp/opencode/build --target finder -j4
```
