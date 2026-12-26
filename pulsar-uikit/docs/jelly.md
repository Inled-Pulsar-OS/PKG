# Jelly: elastic controls

Jelly is the gelatin-like response of the stock controls. A button squashes under the pointer and wobbles back when
released, a switch knob swells and stretches while you drag it, a slider grows a glass capsule, the window's
traffic lights stretch towards the pointer and spring back, popovers and the segmented control overshoot a little.

The effect was **designed by Angelo Mario Pavia** ([@Agnell02010](https://github.com/Agnell02010)) for the Pulsar OS
GTK theme (`pulsaros-gtk-jelly`, a patched GTK 4 with anisotropic spring physics) and ported to uikit from his
version of the toolkit. The spring constants in the stock widgets are his.

## It costs nothing at rest

Jelly never runs a timer. A widget asks for a frame (`requestAnimationFrame()`) only while one of its springs is
still moving and stops asking the moment it settles (the drag release is the loosest and rings for about 1.5 s;
a click is over in a third of a second). An idle window renders nothing, with jelly on or off. Frames are asked one
display refresh apart, so a 60 Hz panel gets one sample per presented frame.

## Switching it on and off

Three things decide, in this order:

1. **Reduce motion wins.** When the desktop asks for less motion (GNOME *Settings > Accessibility > Reduce
   animation*, i.e. `org.gnome.desktop.interface enable-animations=false`, or `UIKIT_REDUCE_MOTION=1`) nothing
   deforms and nothing bounces: `reducedMotion()` is true and `jellyActive()` is false. Not even `.jelly(true)`
   overrides it. The change is picked up live by running apps.
2. **A per-widget override**, inherited by the widgets inside it:

   ```cpp
   Button("Save").jelly(false);                  // this one stays flat
   Button("Wobble").jelly().jellyIntensity(1.5f);
   HStack({...}).jelly(false);                   // everything inside stays flat
   ```

   `jelly(true)` turns it on for that widget even when the global switch is off; `jellyIntensity(x)` overrides the
   global strength (0 = flat, 1 = as designed, up to 1.5). The same exist on the node as `Widget::setJelly()` and
   `setJellyIntensity()`; `Widget::jellyAmount()` returns the resolved value.
3. **The global setting**, from the environment or `~/.config/pulsar/uikit.conf`:

   ```ini
   [uikit]
   jelly=on            # on | off
   jelly-intensity=1.0 # 0 .. 1.5
   ```

   | Variable | Effect |
   |---|---|
   | `UIKIT_JELLY=on\|off\|1\|0` | for this process; wins over the file |
   | `UIKIT_JELLY_INTENSITY=<0..1.5>` | for this process; wins over the file |
   | `UIKIT_REDUCE_MOTION=1\|0` | pretend the desktop asks (or does not ask) for less motion |

   From code: `jellyMode()`, `setJellyMode(JellyMode::Off)`, `jellyIntensity()`, `setJellyIntensity(0.6f)`,
   `jellyActive()`, `reducedMotion()` (header `<uikit/jelly.hpp>`). The setters write `uikit.conf`, so every running
   uikit app follows without restarting.

Flat controls still show their normal hover, press and focus feedback; only the deformation and the overshoot go.

## Writing a jelly widget of your own

`detail::JellyDeform` (`<uikit/jelly_spring.hpp>`) is the spring the stock widgets use. Keep one per widget:

```cpp
// on press: aim at a squash, at the resolved intensity
m_jelly.setAmount(jellyAmount());
m_jelly.pull(0.93f, 0.93f, 1100.0f, 20.0f);          // scale x, scale y, stiffness, damping
// in draw(): advance it, ask for frames only while it moves, draw through the transform
m_jelly.step(dt);                                     // dt from now() - the last draw
if (!m_jelly.settled()) requestAnimationFrame();      // nothing is scheduled at rest
const Affine2D xf = m_jelly.affine(frame());
painter.fillRoundedRectAffine(frame(), radius, fill, Color::transparent(), 0, xf);
```

`pullAt` springs back around an anchor, `pullDir` follows a drag (stretch along the pointer). The `*Affine`
painter calls (`fillRoundedRectAffine`, `strokeRoundedRectAffine`, `fillLinearGradientAffine`, `drawImageAffine`) draw a
shape under any 2D affine transform; the shader maps each pixel back through the inverse, so edges stay anti-aliased.
See `examples/jelly.cpp` for a window with flat, default and extra-gelatin controls.

## Credits

Jelly physics and the stock spring parameters: Angelo Mario Pavia, from `pulsaros-gtk-jelly` and his uikit changes.
Port, settings, reduce-motion and tests: Pulsar OS.
