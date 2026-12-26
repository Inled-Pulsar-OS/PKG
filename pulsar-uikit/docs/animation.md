# Animation

Complete program: [`examples/animation.cpp`](examples/animation.cpp).

uikit animates by **sampling**: a widget stores an `Animated<T>`, tells it where to go, and reads the interpolated
value every time it draws. Time comes from the window's frame clock, so animations are deterministic and testable.

```cpp
Animated<float> m_radius{18.0f};                                   // current value 18, not animating

void onHoverChanged(bool hovered) override {
    m_radius.animateTo(hovered ? 30.0f : 18.0f, now(), Transition::spring());
}
void draw(Painter& p) override {
    float r = sample(m_radius);                                    // value now; requests frames while running
    p.fillCircle(contentRect().center(), r, theme().colors.accent);
}
```

| API | Meaning |
|---|---|
| `Animated<T>(initial)` | `T` can be `float`, `Color`, `Vec2` (`Point`) or `Rect` |
| `animateTo(target, now, Transition)` | start from the *current* value towards `target` (no-op if already heading there) |
| `set(value)` | jump, no animation |
| `value(now)`, `target()`, `isAnimating(now)` | queries |
| `Widget::sample(a)` | `a.value(now())` and `requestAnimationFrame()` while it is running |

`Transition{duration, curve}` with helpers `Transition::none()`, `fast()` (0.15 s), `standard()` (0.25 s),
`spring(duration = 0.35)` (slight overshoot, knobs and toggles) and `bouncy(duration = 0.45)` (popovers).
Curves: `Linear`, `EaseOut`, `EaseInOut`, `Spring`, `Bouncy`; `applyCurve(curve, t)` maps `t ∈ [0,1]`.

Rules of thumb:

* Use `animateTo` from event handlers, `sample` from `draw`. Never loop with timers to animate.
* Stock controls already animate hover, press, focus and toggling (`ControlView` has `m_hover`, `m_press`,
  `m_focus`). Subclass `ControlView` and read `hoverAmount()`, `pressAmount()`, `focusAmount()` (0..1) to blend your
  own colours.
* Animations only render while running; an idle window costs nothing. Call `requestAnimationFrame()` yourself if
  something other than an `Animated` changes over time (a video frame, a clock).
* `ThemeMetrics::animationFast` and `animation` are the system durations; honour them for consistency.
* Scrolling physics (momentum, rubber band) are in `ScrollPhysics`, usable for your own scrolling widgets, see
  [custom widgets](drawing.md).
* The stock controls also deform elastically ("jelly"); it is per widget and global switchable and always
  yields to the desktop's reduce-motion setting, see [jelly](jelly.md). Check `reducedMotion()` before adding
  decorative motion of your own.
