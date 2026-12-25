#version 440
// Liquid Glass lettering. Model after ybouane/liquidglass (MIT): the glyph alpha becomes a bevel height field,
// its gradient gives a surface normal, and the normal drives (1) refraction of the *sharp* backdrop with a little
// chromatic aberration, (2) Fresnel, (3) multi-light Blinn-Phong highlights and (4) an inner edge stroke.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 size;       // item size in pixels
    vec2 srcOrigin;  // item top-left inside the backdrop texture, in pixels
    vec2 srcSize;    // backdrop texture size in pixels
    float blur;      // backdrop softness inside the glass, in pixels
    float frost;     // slight white lift 0..1
    float refract;   // refraction strength
    float bevel;     // bevel width in pixels (about a third of the stroke width)
} ubuf;

layout(binding = 1) uniform sampler2D source;   // the label (layer texture)
layout(binding = 2) uniform sampler2D src;      // backdrop

float alphaAt(vec2 px) { return texture(source, px / ubuf.size).a; }

// Smoothed coverage and its gradient from ONE set of taps (Gaussian and derivative of Gaussian over four rings).
// A handful of fixed taps makes a stepped height field whose steps show up as facets in the normal; many taps
// with smooth weights give a continuous surface, so the highlights flow instead of showing the sampling pattern.
const float TAU = 6.2831853;
void smoothCoverage(vec2 px, out float h, out vec2 grad) {
    float sigma = max(ubuf.bevel * 0.85, 0.75);
    float sumA = 0.0, sumW = 0.0;
    vec2 sumG = vec2(0.0);
    // centre
    float a0 = alphaAt(px);
    sumA += a0; sumW += 1.0;
    float rr[4] = float[4](0.55, 1.15, 1.85, 2.7);
    int   nn[4] = int[4](8, 12, 16, 20);
    for (int k = 0; k < 4; ++k) {
        float r = rr[k] * sigma;
        float w = exp(-0.5 * rr[k] * rr[k]);
        // each ring is rotated a little so no two rings share directions
        float rot = float(k) * 0.37;
        for (int i = 0; i < nn[k]; ++i) {
            float ang = rot + TAU * float(i) / float(nn[k]);
            vec2 d = vec2(cos(ang), sin(ang));
            float a = alphaAt(px + d * r);
            // ring weight is per-area: spread over its taps
            float wk = w * rr[k] / float(nn[k]) * 8.0;
            sumA += a * wk;
            sumW += wk;
            sumG += d * (a * wk * rr[k]);
        }
    }
    h = sumA / sumW;
    grad = sumG / (sumW * sigma);
}

// The bevel profile (a circular arc) over the smoothed coverage; returns height and the slope of that surface.
void bevelSurface(vec2 px, out float hgt, out vec2 slope) {
    float h; vec2 g;
    smoothCoverage(px, h, g);
    h = clamp(h * 1.08, 0.0, 1.0);
    float q = 1.0 - h;
    hgt = sqrt(max(1.0 - q * q, 0.0));
    float dH = q / max(hgt, 0.18);                            // d(height)/d(coverage), bounded at the very rim
    slope = g * dH * 1.15;
}

vec3 backdrop(vec2 px) {
    return texture(src, clamp((ubuf.srcOrigin + px) / ubuf.srcSize, vec2(0.001), vec2(0.999))).rgb;
}

vec3 softBackdrop(vec2 px, float radius) {
    vec3 sum = backdrop(px) * 3.0;
    for (int i = 0; i < 12; ++i) {
        float a = float(i) * 0.5235988 + 0.3;
        float r = radius * (0.55 + 0.45 * float(i % 3) * 0.5);
        sum += backdrop(px + vec2(cos(a), sin(a)) * r);
    }
    return sum / 15.0;
}

void main() {
    vec2 px = qt_TexCoord0 * ubuf.size;
    float cover = alphaAt(px);
    if (cover <= 0.004) {
        fragColor = vec4(0.0);
        return;
    }

    float hC; vec2 hGrad;
    bevelSurface(px, hC, hGrad);
    hGrad *= ubuf.bevel * 0.5;                                 // ~ slope per bevel width
    vec3 N = normalize(vec3(-hGrad * 2.2, 1.0));

    // Refraction: look through the glass to where the rim bends the light from.
    float edgeAmt = 1.0 - hC;                                  // 1 at the rim, 0 on the flat top
    vec2 refr = -hGrad * ubuf.refract * ubuf.bevel * 5.0;
    vec2 ca = N.xy * ubuf.bevel * (0.12 + 0.48 * edgeAmt);                    // chromatic aberration in px
    vec2 base = px + refr;
    vec3 col = vec3(softBackdrop(base + ca, ubuf.blur).r,
                    softBackdrop(base, ubuf.blur).g,
                    softBackdrop(base - ca, ubuf.blur).b);

    float lum = dot(col, vec3(0.299, 0.587, 0.114));
    col = mix(vec3(lum), col, 1.15);
    col *= 1.0 + 0.10 * hC;
    col = mix(col, vec3(1.0), ubuf.frost);

    // Fresnel + Blinn-Phong from several lights (as in the reference).
    float fres = pow(1.0 - abs(N.z), 3.0);
    vec3 V = vec3(0.0, 0.0, 1.0);
    vec3 H1 = normalize(normalize(vec3(-0.4, -0.7, 1.0)) + V);   // key light, top-left
    vec3 H2 = normalize(normalize(vec3(0.3, 0.5, 1.0)) + V);     // fill, bottom-right
    float spec = pow(max(dot(N, H1), 0.0), 60.0) * 1.1 + pow(max(dot(N, H2), 0.0), 40.0) * 0.35;
    float topLight = 0.5 + 0.5 * dot(normalize(hGrad + 1e-5), normalize(vec2(0.45, 0.8)));

    col += vec3(spec);
    col += vec3(fres * (0.25 + 0.35 * topLight));
    // Thin inner stroke along the outline.
    float stroke = smoothstep(0.55, 0.0, hC) * smoothstep(0.0, 0.2, cover);
    col += vec3(stroke * (0.18 + 0.30 * topLight));

    fragColor = vec4(clamp(col, 0.0, 1.0), 1.0) * (cover * ubuf.qt_Opacity);
}
