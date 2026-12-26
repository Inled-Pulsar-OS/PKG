#pragma once

#include <algorithm>
#include <cmath>

#include "geometry.hpp"

namespace uikit {

/// 2D affine transform: x' = xx*x + xy*y + tx, y' = yx*x + yy*y + ty.
struct Affine2D {
    float xx = 1, yx = 0, xy = 0, yy = 1, tx = 0, ty = 0;

    [[nodiscard]] Point apply(Point p) const { return {xx * p.x + xy * p.y + tx, yx * p.x + yy * p.y + ty}; }
    [[nodiscard]] bool isIdentity(float eps = 1e-4f) const {
        return std::abs(xx - 1) < eps && std::abs(yx) < eps && std::abs(xy) < eps && std::abs(yy - 1) < eps &&
               std::abs(tx) < eps && std::abs(ty) < eps;
    }
};

namespace detail {

/// Damped spring for the jelly deformations (knobs, buttons, traffic lights).
/// Units are scale/offset factors; stiffness/damping are tuned per widget.
/// Integration matches the GTK jelly patch. The weight is only interesting because scale is clamped
/// by JellyDeform (not here).
struct JellySpring {
    float value = 1.0f;
    float velocity = 0.0f;

    void set(float v, float vel = 0.0f) {
        value = v;
        velocity = vel;
    }

    void step(float target, float dt, float stiffness = 650.0f, float damping = 22.0f) {
        if (dt <= 0.0f) return;
        dt = std::min(dt, 0.05f);
        int steps = static_cast<int>(dt / 0.004f) + 1;
        steps = std::min(steps, 16);
        const float h = dt / static_cast<float>(steps);
        for (int i = 0; i < steps; ++i) {
            const float accel = -stiffness * (value - target) - damping * velocity;
            velocity += accel * h;
            value += velocity * h;
        }
        if (std::abs(value - target) < 0.0006f && std::abs(velocity) < 0.006f) {
            value = target;
            velocity = 0.0f;
        }
    }

    [[nodiscard]] bool settled(float target) const {
        return std::abs(value - target) < 0.0008f && std::abs(velocity) < 0.01f;
    }
};

/// 1:1 port of the GTK jelly state (gtkwidget.c, Pulsar patch): two scale springs, a slide spring
/// along the drag direction, an anchor on the widget ("perno") and an exponentially filtered
/// direction vector so crossing the centre never flips the deformation.
struct JellyDeform {
    float x = 1.0f, vx = 0.0f, tx = 1.0f;
    float y = 1.0f, vy = 0.0f, ty = 1.0f;
    float k = 650.0f, c = 22.0f;
    float ax = 0.5f, ay = 0.5f;  // anchor, fraction of the widget size (0.5 = centre)
    float dx = 1.0f, dy = 0.0f;  // direction actually applied (unit vector)
    float ndx = 1.0f, ndy = 0.0f;  // requested direction
    float slide = 0.0f, vslide = 0.0f, tslide = 0.0f;
    float sag = 1.0f;
    bool snap = true;
    float rate = 14.0f;
    /// 0 = flat, 1 = the designed deformation, up to 1.5 (Widget::jellyAmount()). Scales every target below.
    float amount = 1.0f;

    void setAmount(float a) { amount = std::clamp(a, 0.0f, 1.5f); }
    /// A designed target scale `s` (1 = rest) at the current amount.
    [[nodiscard]] float scaled(float s) const { return 1.0f + (s - 1.0f) * amount; }

    /// `_gtk_widget_jelly_pull`: target scales only, anchor and slide stay as they are.
    void pull(float scaleX, float scaleY, float stiffness, float damping) {
        tx = scaled(scaleX);
        ty = scaled(scaleY);
        k = stiffness;
        c = damping;
    }

    /// `_gtk_widget_jelly_pull_at`: target scales + anchor; the slide springs back to zero.
    void pullAt(float scaleX, float scaleY, float anchorX, float anchorY, float stiffness, float damping) {
        tx = scaled(scaleX);
        ty = scaled(scaleY);
        k = stiffness;
        c = damping;
        ax = std::clamp(anchorX, 0.0f, 1.0f);
        ay = std::clamp(anchorY, 0.0f, 1.0f);
        tslide = 0.0f;
    }

    /// `_gtk_widget_jelly_pull_dir`: direct drag deformation (no spring while the pointer moves).
    void pullDir(float along, float across, float angle, float slidePx, float anchorX, float anchorY,
                 float stiffness, float damping) {
        const bool idle = !active();
        along = scaled(along);
        across = scaled(across);
        slidePx *= amount;
        tx = along;
        ty = across;
        k = stiffness;
        c = damping;
        x = along;
        y = across;
        vx = 0.0f;
        vy = 0.0f;
        ax = std::clamp(anchorX, 0.0f, 1.0f);
        ay = std::clamp(anchorY, 0.0f, 1.0f);
        ndx = std::cos(angle);
        ndy = std::sin(angle);
        rate = 60.0f;
        if (idle) {
            dx = ndx;
            dy = ndy;
            sag = 1.0f;
            snap = true;
        } else {
            snap = false;
        }
        slide = slidePx;
        tslide = slidePx;
        vslide = 0.0f;
    }

    /// One tick, same math as gtk_jelly_state_advance().
    void step(float dt) {
        if (dt <= 0.0f) return;
        dt = std::min(dt, 0.05f);
        int steps = static_cast<int>(dt / 0.004f) + 1;
        steps = std::min(steps, 16);
        const float h = dt / static_cast<float>(steps);
        for (int i = 0; i < steps; ++i) {
            vx += (-k * (x - tx) - c * vx) * h;
            x += vx * h;
            vy += (-k * (y - ty) - c * vy) * h;
            y += vy * h;
            vslide += (-1200.0f * (slide - tslide) - 70.0f * vslide) * h;
            slide += vslide * h;
        }
        sag = 1.0f;
        float len = std::sqrt(dx * dx + dy * dy);
        const float alpha = 1.0f - std::exp(-rate * dt);
        if (!snap && len > 0.0001f) {
            const float dot = (dx * ndx + dy * ndy) / len;
            const float off = 1.0f - std::clamp(dot, -1.0f, 1.0f);
            sag = 1.0f - 0.10f * std::clamp(off, 0.0f, 1.0f);
        }
        dx += (ndx - dx) * alpha;
        dy += (ndy - dy) * alpha;
        len = std::sqrt(dx * dx + dy * dy);
        if (len > 0.05f) {
            dx /= len;
            dy /= len;
        } else {
            if (ndx != 0.0f || ndy != 0.0f) {
                dx = ndx;
                dy = ndy;
            }
            len = std::sqrt(dx * dx + dy * dy);
            if (len > 0.0f) {
                dx /= len;
                dy /= len;
            }
        }
        snap = false;
        x = std::clamp(x, 0.30f, 2.80f);
        y = std::clamp(y, 0.30f, 2.80f);
        vx = std::clamp(vx, -25.0f, 25.0f);
        vy = std::clamp(vy, -25.0f, 25.0f);
        slide = std::clamp(slide, -10.0f, 10.0f);
        vslide = std::clamp(vslide, -25.0f, 25.0f);
        if (settled()) {
            x = tx;
            y = ty;
            vx = vy = 0.0f;
            slide = tslide;
            vslide = 0.0f;
            dx = ndx;
            dy = ndy;
            sag = 1.0f;
            snap = true;
        }
    }

    [[nodiscard]] bool settled() const {
        return std::abs(x - tx) < 0.0006f && std::abs(y - ty) < 0.0006f && std::abs(slide - tslide) < 0.010f &&
               std::abs(vx) < 0.010f && std::abs(vy) < 0.010f && std::abs(vslide) < 0.10f &&
               std::abs(dx - ndx) < 0.002f && std::abs(dy - ndy) < 0.002f;
    }

    /// gtk_widget_jelly_active(): true while the widget is visibly deformed.
    [[nodiscard]] bool active() const {
        return !(std::abs(x - 1.0f) < 0.0005f && std::abs(y - 1.0f) < 0.0005f);
    }

    /// The deform the widget renderer applies (gtkwidget.c): clamped scales, unit direction.
    void renderScale(float& s1, float& s2, Vec2& u) const {
        s1 = std::clamp(x * sag, 0.72f, 1.26f);
        s2 = std::clamp(y * sag, 0.86f, 1.04f);
        u = {dx, dy};
        const float len = std::sqrt(u.x * u.x + u.y * u.y);
        if (len < 0.1f) {
            u = {1.0f, 0.0f};
        } else {
            u.x /= len;
            u.y /= len;
        }
    }

    /// Local -> window affine transform for a widget occupying `frame`.
    [[nodiscard]] Affine2D affine(const Rect& frame) const {
        return affine(frame, 0.72f, 1.26f, 0.86f, 1.04f);
    }
    /// Same, with explicit render clamps (the switch bead is allowed to swell taller on press).
    [[nodiscard]] Affine2D affine(const Rect& frame, float minS1, float maxS1, float minS2, float maxS2) const {
        const float s1 = std::clamp(x * sag, minS1, maxS1);
        const float s2 = std::clamp(y * sag, minS2, maxS2);
        Vec2 u{dx, dy};
        const float len = std::sqrt(u.x * u.x + u.y * u.y);
        if (len < 0.1f) u = {1.0f, 0.0f};
        else { u.x /= len; u.y /= len; }
        const Point pivot{frame.x + frame.width * ax, frame.y + frame.height * ay};
        const float xx = s1 * u.x * u.x + s2 * u.y * u.y;
        const float xy = (s1 - s2) * u.x * u.y;
        const float yy = s1 * u.y * u.y + s2 * u.x * u.x;
        Affine2D t;
        t.xx = xx;
        t.yx = xy;
        t.xy = xy;
        t.yy = yy;
        t.tx = pivot.x - (xx * pivot.x + xy * pivot.y) + u.x * slide;
        t.ty = pivot.y - (xy * pivot.x + yy * pivot.y) + u.y * slide;
        return t;
    }
};

}  // namespace detail
}  // namespace uikit
