#version 330 core
#ifdef VULKAN
// The same source is compiled to SPIR-V; GLSL 330 needs these for explicit locations and bindings.
#extension GL_ARB_separate_shader_objects : require
#extension GL_ARB_shading_language_420pack : require
#define LOC(n) layout(location = n)
#define BINDING(n) layout(set = 0, binding = n)
#else
#define LOC(n)
#define BINDING(n)
#endif
// Uber-shader for every 2D primitive. Shapes are signed distance fields evaluated in pixels, so
// edges are anti-aliased over exactly one device pixel at any scale.

LOC(0) in vec2 v_pixel;
LOC(1) in vec2 v_uv;
LOC(2) flat in vec4 v_shape;
LOC(3) flat in vec4 v_radii;
LOC(4) flat in vec4 v_color;
LOC(5) flat in vec4 v_color2;
LOC(6) flat in vec4 v_gradient;
LOC(7) flat in vec4 v_params;
LOC(8) flat in vec4 v_clip;
LOC(9) flat in vec4 v_rclip;
LOC(10) flat in vec4 v_clip2;
LOC(11) flat in vec4 v_extra;
LOC(12) flat in vec4 v_extra2;  // backdrops: legibleLow, legibleHigh  // backdrops: dispersion, magnify, glow, interaction

BINDING(0) uniform sampler2D u_texture;
BINDING(1) uniform sampler2D u_texture1;  // video chroma (UV, or U)
BINDING(2) uniform sampler2D u_texture2;  // video V (planar formats)
#ifdef VULKAN
layout(push_constant) uniform Push { vec2 u_viewport; };
#else
uniform vec2 u_viewport;
#endif

LOC(0) out vec4 o_color;

const int kFill = 0;
const int kShadow = 1;
const int kImage = 2;
const int kGlyph = 3;
const int kLine = 4;
const int kGradient = 5;
const int kBackdrop = 6;
const int kArc = 7;
const int kTriangle = 8;
const int kVideo = 9;

// Limited/full-range YUV to sRGB for the common matrices.
vec3 yuvToRgb(float y, vec2 uv, int matrix, bool fullRange) {
    if (fullRange) {
        uv -= 0.5;
    } else {
        y = (y - 16.0 / 255.0) * (255.0 / 219.0);
        uv = (uv - 128.0 / 255.0) * (255.0 / 224.0);
    }
    vec3 rgb;
    if (matrix == 0)
        rgb = vec3(y + 1.402 * uv.y, y - 0.344136 * uv.x - 0.714136 * uv.y, y + 1.772 * uv.x);
    else if (matrix == 2)
        rgb = vec3(y + 1.4746 * uv.y, y - 0.164553 * uv.x - 0.571353 * uv.y, y + 1.8814 * uv.x);
    else
        rgb = vec3(y + 1.5748 * uv.y, y - 0.187324 * uv.x - 0.468124 * uv.y, y + 1.8556 * uv.x);
    return clamp(rgb, 0.0, 1.0);
}

// Signed distance to a triangle (Inigo Quilez).
float sdTriangle(vec2 p, vec2 p0, vec2 p1, vec2 p2) {
    vec2 e0 = p1 - p0, e1 = p2 - p1, e2 = p0 - p2;
    vec2 v0 = p - p0, v1 = p - p1, v2 = p - p2;
    vec2 pq0 = v0 - e0 * clamp(dot(v0, e0) / dot(e0, e0), 0.0, 1.0);
    vec2 pq1 = v1 - e1 * clamp(dot(v1, e1) / dot(e1, e1), 0.0, 1.0);
    vec2 pq2 = v2 - e2 * clamp(dot(v2, e2) / dot(e2, e2), 0.0, 1.0);
    float s = sign(e0.x * e2.y - e0.y * e2.x);
    vec2 d = min(min(vec2(dot(pq0, pq0), s * (v0.x * e0.y - v0.y * e0.x)),
                     vec2(dot(pq1, pq1), s * (v1.x * e1.y - v1.y * e1.x))),
                 vec2(dot(pq2, pq2), s * (v2.x * e2.y - v2.y * e2.x)));
    return -sqrt(d.x) * sign(d.y);
}

// Rounded box with per-corner radii (tl, tr, br, bl); y grows downwards.
float sdRoundBox(vec2 p, vec2 halfSize, vec4 r) {
    float radius = p.x > 0.0 ? (p.y > 0.0 ? r.z : r.y) : (p.y > 0.0 ? r.w : r.x);
    vec2 q = abs(p) - halfSize + radius;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - radius;
}

// Lens profile adapted from MyGo's MIT-licensed glass plugin.
// See third_party/mygo/LICENSE and NOTICE. Guard the exact outer edge: the
// profile's tangent becomes vertical there, and must stay finite on both GPUs.
float glassLens(float depth, float bezel) {
    if (bezel <= 0.0 || depth >= bezel) return 0.0;
    float u = 1.0 - clamp(depth / bezel, 0.0, 1.0);
    float v = max(1.0 - u*u*u*u, 0.0);
    float a = sqrt(v * sqrt(v));
    float b = u*u*u;
    float n = max(length(vec2(a, b)), 0.0001);
    float sn = b / n, cs = a / n;
    float st = sn / 1.5, ct = sqrt(max(1.0 - st*st, 0.0));
    return (sn*ct - cs*st) / max(cs*ct + sn*st, 0.0001) / 1.118034;
}

vec2 glassNormal(vec2 p, vec2 halfSize, vec4 radii) {
    float radius = p.x > 0.0 ? (p.y > 0.0 ? radii.z : radii.y) : (p.y > 0.0 ? radii.w : radii.x);
    vec2 q = abs(p) - halfSize + radius;
    vec2 corner = max(q, 0.0);
    if (dot(corner, corner) > 0.0001) return sign(p) * normalize(corner);
    return q.x > q.y ? vec2(sign(p.x), 0.0) : vec2(0.0, sign(p.y));
}

float sdSegment(vec2 p, vec2 a, vec2 b) {
    vec2 pa = p - a;
    vec2 ba = b - a;
    float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-6), 0.0, 1.0);
    return length(pa - ba * h);
}

// Arc of a circle centred at the origin, from angle a0 sweeping `sweep` radians (clockwise on screen).
float sdArc(vec2 p, float radius, float a0, float sweep) {
    float a = atan(p.y, p.x) - a0;
    a = mod(a, 6.28318530718);
    if (a <= sweep) return abs(length(p) - radius);
    vec2 e0 = radius * vec2(cos(a0), sin(a0));
    vec2 e1 = radius * vec2(cos(a0 + sweep), sin(a0 + sweep));
    return min(length(p - e0), length(p - e1));
}

// --- Gaussian rounded-box shadow (Evan Wallace, "Fast rounded rectangle shadows") -------------
float gaussian(float x, float sigma) {
    return exp(-(x * x) / (2.0 * sigma * sigma)) / (2.50662827463 * sigma);
}
vec2 erf2(vec2 x) {
    vec2 s = sign(x), a = abs(x);
    x = 1.0 + (0.278393 + (0.230389 + 0.078108 * (a * a)) * a) * a;
    x *= x;
    return s - s / (x * x);
}
float shadowX(float x, float y, float sigma, float corner, vec2 halfSize) {
    float delta = min(halfSize.y - corner - abs(y), 0.0);
    float curved = halfSize.x - corner + sqrt(max(0.0, corner * corner - delta * delta));
    vec2 integral = 0.5 + 0.5 * erf2((x + vec2(-curved, curved)) * (0.70710678 / sigma));
    return integral.y - integral.x;
}
float roundedBoxShadow(vec2 p, vec2 halfSize, float sigma, float corner) {
    float low = p.y - halfSize.y;
    float high = p.y + halfSize.y;
    float start = clamp(-3.0 * sigma, low, high);
    float end = clamp(3.0 * sigma, low, high);
    float stepSize = (end - start) / 4.0;
    float y = start + stepSize * 0.5;
    float value = 0.0;
    for (int i = 0; i < 4; i++) {
        value += shadowX(p.x, p.y - y, sigma, corner, halfSize) * gaussian(y, sigma) * stepSize;
        y += stepSize;
    }
    return value;
}

float hash(vec2 p) {
    return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453);
}

float coverage(float d) { return clamp(0.5 - d, 0.0, 1.0); }

// Blurred scene at a pixel position (clamped, with a half-texel inset); u_texture is the blur chain's top level.
vec4 glassSample(vec2 pixel) {
    pixel = clamp(pixel, vec2(0.5), u_viewport - 0.5);
    return texture(u_texture, vec2(pixel.x / u_viewport.x, 1.0 - pixel.y / u_viewport.y));
}

void main() {
    int type = int(v_params.x + 0.5);
    vec2 p = v_pixel - v_shape.xy;
    vec4 color = v_color;
    float alpha = 1.0;

    if (type == kFill) {
        if (v_params.w > 0.5) {
            vec2 rel = v_pixel - v_extra2.xy;
            p = vec2(v_extra.x * rel.x + v_extra.y * rel.y, v_extra.z * rel.x + v_extra.w * rel.y) - v_shape.xy;
        }
        float d = sdRoundBox(p, v_shape.zw, v_radii);
        float stroke = v_params.y;
        alpha = coverage(d);
        if (stroke > 0.0) {
            // Inner border: blend border colour over fill within `stroke` pixels of the edge.
            float inner = coverage(d + stroke);
            color = mix(v_color2, v_color, inner);
        }
    } else if (type == kShadow) {
        alpha = roundedBoxShadow(p, v_shape.zw, max(v_params.z, 0.5), v_radii.x);
        if (v_params.y > 0.5) {
            float cutout = sdRoundBox(v_pixel - v_gradient.xy, v_gradient.zw, vec4(v_color2.x));
            alpha *= 1.0 - coverage(cutout);
        }
    } else if (type == kImage) {
        alpha = coverage(sdRoundBox(p, v_shape.zw, v_radii));
        vec2 iuv = v_uv;
        if (v_params.w > 0.5) {
            // Affine-warped image (jelly deformation): map the pixel back through the inverse
            // transform to texture space. Outside [0, 1] is transparent, never wrapped.
            iuv = vec2(dot(v_extra.xyz, vec3(v_pixel, 1.0)),
                       dot(vec3(v_extra.w, v_extra2.xy), vec3(v_pixel, 1.0)));
            if (iuv.x < 0.0 || iuv.x > 1.0 || iuv.y < 0.0 || iuv.y > 1.0) alpha = 0.0;
        }
        color = texture(u_texture, iuv) * v_color.a;
    } else if (type == kGlyph) {
        float a = texture(u_texture, v_uv).r;
        // Gamma tweak per text colour: dark-on-light text needs a little emboldening to match
        // the weight of macOS text rendering, light-on-dark slightly less.
        alpha = pow(a, v_params.w);
    } else if (type == kLine) {
        float d = sdSegment(v_pixel, v_shape.xy, v_shape.zw) - v_params.y;
        alpha = coverage(d);
    } else if (type == kGradient) {
        vec2 lp = v_pixel;
        if (v_params.w > 0.5) {
            vec2 rel = v_pixel - v_extra2.xy;
            lp = vec2(v_extra.x * rel.x + v_extra.y * rel.y, v_extra.z * rel.x + v_extra.w * rel.y);
        }
        alpha = coverage(sdRoundBox(lp - v_shape.xy, v_shape.zw, v_radii));
        vec2 g0 = v_gradient.xy;
        vec2 g1 = v_gradient.zw;
        vec2 dir = g1 - g0;
        float t = clamp(dot(lp - g0, dir) / max(dot(dir, dir), 1e-6), 0.0, 1.0);
        color = mix(v_color, v_color2, t);
    } else if (type == kBackdrop) {
        // ---- Liquid Glass -------------------------------------------------------------------
        // v_gradient: bezel (px), max displacement (px), rim strength, scale
        // v_extra:    dispersion, magnify, glow, interaction
        // v_color2:   toneLow, toneHigh, toneCurve, adaptive      v_clip2.z: dim
        float scale = max(v_gradient.w, 0.5);
        float distance = sdRoundBox(p, v_shape.zw, v_radii);
        alpha = coverage(distance);
        float edge = max(-distance, 0.0);  // exact distance to the outline: used by the rim light
        float minHalf = min(v_shape.z, v_shape.w);
        float bezel = min(v_gradient.x, minHalf);
        // The lens works on a copy of the outline whose corner radii are at least the bezel width, so
        // the iso-depth lines in the bezel are circular arcs: no crease along the corner diagonals,
        // for any radius, and capsules/circles degenerate cleanly (the profile is 0 at depth = bezel).
        vec4 lensRadii = min(max(v_radii, vec4(bezel)), vec4(minHalf));
        float depth = max(-sdRoundBox(p, v_shape.zw, lensRadii), 0.0);
        vec2 normal = glassNormal(p, v_shape.zw, lensRadii);
        float interaction = v_extra.w;

        // Refraction pulls the image from further inside, plus a gentle zoom towards the centre.
        vec2 shift = -normal * (v_gradient.y * glassLens(depth, bezel)) - p * v_extra.y;
        vec2 base = v_pixel;
        float k = v_extra.x * 0.5;  // chromatic dispersion: R bends more than G, B less
        vec3 bg;
        if (k > 0.0) {
            bg.r = glassSample(base + shift * (1.0 + k)).r;
            bg.g = glassSample(base + shift).g;
            bg.b = glassSample(base + shift * (1.0 - k)).b;
        } else {
            bg = glassSample(base + shift).rgb;
        }

        // Vibrancy and tone: the backdrop luminance is remapped into [low, high] (identity for Liquid Glass; the
        // classic material uses it to compress contrast), then a local legibility adjustment lifts content darker
        // than legibleLow or pulls down content brighter than legibleHigh. No global grey veil.
        float lo = v_color2.x, hi = v_color2.y;
        float l = dot(bg, vec3(0.2126, 0.7152, 0.0722));
        float tone = mix(lo, hi, 1.0 - pow(max(1.0 - l, 0.0), v_color2.z));
        bg = clamp(vec3(tone) + (bg - l) * v_params.z * (hi - lo), 0.0, 1.0);
        float l2 = dot(bg, vec3(0.2126, 0.7152, 0.0722));
        bg = clamp(bg + vec3(max(v_extra2.x - l2, 0.0) - max(l2 - v_extra2.y, 0.0)) * v_color2.w, 0.0, 1.0);
        bg *= 1.0 - v_clip2.z;                                // dimming layer
        vec3 tinted = bg * (1.0 - v_color.a) + v_color.rgb;  // tint is premultiplied

        // Pressed / hovered: the glass lights up.
        tinted = 1.0 - (1.0 - tinted) * (1.0 - 0.14 * interaction);

        // Specular rim: a crisp ~1 pt line at the outline, brightest where the edge faces the top-left light and
        // (a little less) the opposite bounce at the bottom-right, almost nothing at the other two corners; plus a
        // faint inner glow just inside it.
        float ndl = dot(normal, normalize(vec2(-0.6, -0.8)));
        float facing = pow(abs(ndl), 1.6) * (ndl > 0.0 ? 1.0 : 0.8);
        float rimMask = 0.12 + 0.88 * facing;
        float rimGain = v_gradient.z * (1.0 + 0.5 * interaction);
        float e = max(edge - 0.5, 0.0) / scale;
        float line = exp(-e * e / 0.85);
        float halo = exp(-edge / max(bezel * 0.5, 3.0 * scale));
        float spec = rimGain * rimMask * (line + v_extra.z * 0.22 * halo);
        tinted = 1.0 - (1.0 - tinted) * (1.0 - clamp(spec, 0.0, 1.0));

        // Grain: also dithers the 8-bit output so wide gradients do not band.
        tinted += (hash(floor(v_pixel)) - 0.5) * v_params.w;
        color = vec4(clamp(tinted, 0.0, 1.0), 1.0);
        alpha *= v_clip2.y;  // group opacity (fading popovers); colour is opaque, so premultiplying below is exact
        if (v_params.y > 0.0) {
            float fy = (p.y + v_shape.w) / (2.0 * v_shape.w);
            alpha *= 1.0 - smoothstep(1.0 - v_params.y, 1.0, fy);
        }
    } else if (type == kVideo) {
        alpha = coverage(sdRoundBox(p, v_shape.zw, v_radii));
        float y = texture(u_texture, v_uv).r;
        vec2 uv = v_params.y > 0.5 ? vec2(texture(u_texture1, v_uv).r, texture(u_texture2, v_uv).r)
                                   : texture(u_texture1, v_uv).rg;
        color = vec4(yuvToRgb(y, uv, int(v_params.z + 0.5), v_params.w > 0.5), 1.0) * v_color.a;
    } else if (type == kTriangle) {
        alpha = coverage(sdTriangle(v_pixel, v_shape.xy, v_shape.zw, v_gradient.xy) - v_gradient.z);
    } else if (type == kArc) {
        float d = sdArc(p, v_shape.z, v_gradient.x, v_gradient.y) - v_params.y;
        alpha = coverage(d);
    }

    // Clips (pixels): the plain intersection rect, then the innermost rounded rect.
    vec2 clipCenter = (v_clip.xy + v_clip.zw) * 0.5;
    vec2 clipHalf = (v_clip.zw - v_clip.xy) * 0.5;
    alpha *= coverage(sdRoundBox(v_pixel - clipCenter, clipHalf, vec4(0.0)));
    if (v_clip2.x > 0.0) {
        vec2 rc = (v_rclip.xy + v_rclip.zw) * 0.5;
        vec2 rh = (v_rclip.zw - v_rclip.xy) * 0.5;
        alpha *= coverage(sdRoundBox(v_pixel - rc, rh, vec4(v_clip2.x)));
    }
    // Vertical dissolve (sidebars under the pinned header): 0 at fadeTop (v_clip2.w),
    // 1 at fadeBottom (v_extra2.z). Inactive when the two are equal (default 0).
    if (v_extra2.z > v_clip2.w + 0.5) {
        float fy = clamp((v_pixel.y - v_clip2.w) / (v_extra2.z - v_clip2.w), 0.0, 1.0);
        alpha *= fy * fy * (3.0 - 2.0 * fy);
    }

    o_color = color * alpha;
}
