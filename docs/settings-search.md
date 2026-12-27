# Búsqueda de Ajustes (system-settings)

La búsqueda de Ajustes encuentra **cada opción** de cada panel (no solo el nombre de la sección), tolera acentos,
erratas y sinónimos, funciona en el idioma activo y en inglés, y al elegir un resultado abre el panel, hace scroll
hasta la fila y la resalta ~1,5 s.

## Cómo funciona

* **Declaración (un único modelo).** Cada panel declara las filas que se pueden buscar con `PX`/`SX`
  (`system-settings/search.hpp`) en un `search_rows_*.cpp` (CMake los recoge con `GLOB`, no hay que tocar
  `CMakeLists.txt`). No hay una segunda lista en `panels.cpp`: el título del panel sale de `PanelInfo`.
* **Índice.** `search::Index::build` convierte las filas en `Entry {id, panel, título, sección (ruta), descripción,
  keywords, ancla, icono (el del panel)}` con los textos traducidos al idioma activo (`uikit::uiText`) **y** el inglés
  fuente; todo plegado (minúsculas, sin acentos: `á=a`, `ñ=n`) y partido en palabras.
* **Motor** (`search.cpp`, sin dependencias de uikit, se prueba solo):
  * varias palabras con AND; palabras vacías (`de`, `del`, `the`...) ignoradas;
  * por palabra: exacta > prefijo > subcadena > errata (distancia de edición <= 1, solo palabras >= 4 letras; incluye
    letras intercambiadas y errata mientras aún se escribe), con pesos por campo: título > ruta (panel › sección) >
    keywords > descripción;
  * `wifi` encuentra `Wi-Fi` (se indexa también la forma sin separadores);
  * sinónimos ES/EN (`monitor=pantalla`, `red=wifi`, `fondo=wallpaper`, `sonido=audio`, `contraseña=password`,
    `huella=fingerprint`...) en la tabla `synonymGroups()` de `search.cpp`; añade grupos allí;
  * bonus por título exacto / que empieza por la consulta / frase completa, y refuerzo a la fila del panel entero;
  * resultado agrupado por panel (mejor grupo primero), 6 por panel y 40 en total; Enter abre el **mejor** resultado.
  * rendimiento: ~0,4 ms por consulta con 370 filas, < 3 ms con 1400 (test `search_tests`).
* **UI** (`search_ui.cpp`): el campo de la barra lateral cambia el panel de detalle por sugerencias (campo enfocado y
  vacío), resultados (icono del panel, título, ruta, descripción, coincidencias resaltadas) o "Sin resultados".
  Teclado: escribir, `↑ ↓` / `RePág AvPág` mueven la selección, `Enter` abre, `Esc` borra y un segundo `Esc` sale;
  `Ctrl+F` o `/` enfocan el campo. No hay nada que ejecutar en otro hilo: una consulta cuesta microsegundos.
* **Salto a la fila** (`sui::reveal`, `ui::PageView::reveal`): se busca en el panel ya construido el `Label` cuyo texto
  fuente es el **ancla** (por defecto el título), se sube a la fila de la tarjeta (o a la sección entera si el título es
  la cabecera) y se anima el scroll; después se dibuja un pulso de realce. Con animaciones reducidas
  (`uikit::reducedMotion()`) no hay scroll animado ni pulso: realce fijo que se desvanece. Reintenta ~1 s hasta que el
  panel está maquetado. Si el ancla no existe (fila que depende del hardware) solo se abre el panel.

## Línea de órdenes

```
system-settings --search "brillo nocturno"        # id <TAB> puntuación <TAB> ruta › título <TAB> descripción
system-settings --search dns --json --limit 5      # JSON, para otros programas (Search Hub)
system-settings --list-index                      # id <TAB> panel <TAB> título de todas las filas
system-settings --panel appearance --row cursor-size   # deep link: abre y resalta la fila (id = parte tras "panel/")
system-settings --panel displays
```
`--search` y `--list-index` no abren ventana. El idioma sale de `LANG`/`LANGUAGE`.

## Añadir un panel nuevo al buscador

1. Crea `system-settings/search_rows_<panel>.cpp`:

```cpp
#include "search.hpp"
namespace {
const search::Registrar kRows{
    PX("firewall", "Block unwanted incoming connections", "firewall, ufw, ports, security"),   // exactamente una por panel
    SX("firewall", "Rules", "Block incoming connections", "Refuse every connection nobody asked for", "deny, drop, nftables"),
    SXA("firewall", "Rules", "Add rule", "", "open port, tcp", "Rules"),   // si el Label real tiene otro texto
};
}
```
   * `SX(panel, sección, título, descripción, keywords)`: **textos en inglés**, sin `tr()`: el extractor
     (`i18n/uikit_scan.py`, reglas `SX`/`PX`) los mete en el catálogo `pulsar-uikit`. Después
     `i18n/pulsar-i18n update pulsar-uikit` y traduce (`pulsar-i18n fill pulsar-uikit es fichero.json`).
   * `sección` es el rótulo de la tarjeta (ruta de breadcrumb `Pantallas › Luz nocturna`); `""` si no hay.
   * El **ancla** (título por defecto) es el texto fuente exacto de un `Label`/`FormRow` del panel.
   * Usa la descripción que ya muestra la fila cuando exista (ya está traducida).
   * Keywords: sinónimos y lo que el usuario teclearía (`dark mode, tema oscuro`).
2. Registra el panel en `panels.cpp` como siempre (el test lee esa tabla).
3. Ejecuta `ctest -R search_tests`: falla si un panel no tiene exactamente una `PX` y al menos una `SX`, si hay ids
   duplicados, o si un ancla no aparece como literal entre comillas en el `.cpp` que define el panel.

## Tests

`search_tests` (CMake `-DSYSTEM_SETTINGS_BUILD_TESTS=ON`): plegado de acentos, distancia de edición, relevancia,
errata, sinónimos, resaltado, ~30 consultas reales (`brillo nocturno`, `dns`, `tamaño del cursor`, `tema oscuro`,
`contraseña`, `huella`, `zona horaria`, `bloqueo de pantalla`, `atajos`, `impresora`...), velocidad (>= 600 filas,
< 5 ms) y cobertura de las filas declaradas. `search_tests --report` imprime la tabla de abajo.
Las capturas headless (Xvfb, HOME falso) se hacen con `SETTINGS_SEARCH_DEMO="texto" [SETTINGS_SEARCH_OPEN=1]
UIKIT_SCREENSHOT=/ruta.png system-settings --panel wifi`.

## Cobertura (filas indexadas por panel)

| Panel | Id | Source | Entries |
|---|---|---|---:|
| Wi-Fi | `wifi` | `panels_network.cpp` | 11 |
| Bluetooth | `bluetooth` | `panels_network.cpp` | 5 |
| Network | `network` | `panels_network.cpp` | 14 |
| Pulsar Phone | `phone` | `panels_vpn.cpp` | 7 |
| Notifications | `notifications` | `panels_desktop.cpp` | 6 |
| Sound | `sound` | `panels_devices.cpp` | 13 |
| General | `about` | `panels_system.cpp` | 5 |
| Appearance | `appearance` | `panels_desktop.cpp` | 35 |
| Accessibility | `accessibility` | `panels_input.cpp` | 28 |
| Desktop & Dock | `multitasking` | `panels_desktop.cpp` | 12 |
| Isle | `isle` | `panels_desktop.cpp` | 7 |
| Draw to Search | `circle` | `panels_circle.cpp` | 16 |
| Displays | `displays` | `panels_devices.cpp` | 22 |
| Battery | `power` | `panels_devices.cpp` | 12 |
| Performance | `optimizer` | `panels_optimizer.cpp` | 6 |
| Privacy & Security | `privacy` | `panels_system.cpp` | 18 |
| Firewall | `firewall` | `panels_firewall.cpp` | 6 |
| Ad Blocker | `adblock` | `panels_adblock.cpp` | 6 |
| Keyboard | `keyboard` | `panels_input.cpp` | 50 |
| Mouse & Touchpad | `mouse` | `panels_input.cpp` | 19 |
| Printers & Scanners | `printers` | `panels_printing.cpp` | 6 |
| Drivers | `drivers` | `panels_drivers.cpp` | 2 |
| Sayri | `search` | `panels_desktop.cpp` | 23 |
| Users & Groups | `users` | `panels_system.cpp` | 8 |
| Date & Time | `datetime` | `panels_system.cpp` | 11 |
| Language & Region | `region` | `panels_system.cpp` | 4 |
| Default Apps | `apps` | `panels_desktop.cpp` | 12 |
| Inled Account | `account` | `panels_system.cpp` | 3 |
| Login Items | `autostart` | `panels_kwin.cpp` | 2 |
| **Total** | | | **369** |

Paneles con menos granularidad:

* **Drivers** (2): la lista de dispositivos es dinámica (depende del hardware detectado); solo se indexa la tarjeta.
* **Printers & Scanners**, **Wi-Fi**, **Bluetooth**, **Network**: las redes, impresoras y dispositivos concretos son
  datos vivos, no ajustes: se indexan las secciones y las acciones (olvidar red, cancelar trabajos...).
* **Language & Region** (4), **Login Items** (2), **Inled Account** (3): pocas filas reales; el resto son diálogos.
* Los diálogos emergentes (selector de zona horaria, grabar atajo, cuentas) se alcanzan por la fila que los abre.
* Variante **KDE Plasma** (`panels_kde.cpp`, `panels_kwin.cpp`): se reutilizan las mismas filas; las que no existen
  allí abren el panel sin resaltar.
* Wellbeing / Screen Time (`wellbeingPanel`) no está registrado en `panels.cpp`, así que no se indexa.
* No existen paneles de Almacenamiento ni Actualizaciones en Settings.

## Propuesta: Search Hub / Spotlight

`system-settings --search "texto" --json` ya devuelve `id, panel, title, path, description, score, anchor` sin abrir
ventana (~20 ms con arranque). Un proveedor de Search Hub puede ejecutarlo por consulta (o cachear
`--list-index`) y lanzar `system-settings --panel <panel> --row <id sin panel/>` al elegir. No se ha tocado
`pulsaros-search-hub` (Rust): queda como propuesta.

## Limitaciones conocidas

* uikit no expone roles de accesibilidad: la lista de resultados es navegable por teclado y legible (alto contraste de
  texto), pero no anuncia estados a lectores de pantalla.
* Los títulos que ya se traducen con `uiText` antes de crear la fila (p. ej. `Icon & widget style`) se localizan
  comparando también el texto traducido.
