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

// Height of the glyph: softened coverage run through a circular bevel profile.
float height(vec2 px) {
    float r = ubuf.bevel;
    float s = alphaAt(px) * 2.0;
    s += alphaAt(px + vec2(r, 0.0)) + alphaAt(px - vec2(r, 0.0)) + alphaAt(px + vec2(0.0, r)) + alphaAt(px - vec2(0.0, r));
    s += (alphaAt(px + vec2(r, r)) + alphaAt(px - vec2(r, r)) + alphaAt(px + vec2(r, -r)) + alphaAt(px - vec2(r, -r))) * 0.7;
    s += (alphaAt(px + vec2(2.0 * r, 0.0)) + alphaAt(px - vec2(2.0 * r, 0.0)) + alphaAt(px + vec2(0.0, 2.0 * r)) + alphaAt(px - vec2(0.0, 2.0 * r))) * 0.5;
    float h = clamp(s / 9.8, 0.0, 1.0);
    return sqrt(max(1.0 - (1.0 - h) * (1.0 - h), 0.0));
}

vec3 backdrop(vec2 px) {
    return texture(src, clamp((ubuf.srcOrigin + px) / ubuf.srcSize, vec2(0.001), vec2(0.999))).rgb;
}

vec3 softBackdrop(vec2 px, float radius) {
    vec3 sum = backdrop(px) * 2.0;
    for (int i = 0; i < 6; ++i) {
        float a = float(i) * 1.0471976;
        sum += backdrop(px + vec2(cos(a), sin(a)) * radius);
    }
    return sum / 8.0;
}

void main() {
    vec2 px = qt_TexCoord0 * ubuf.size;
    float cover = alphaAt(px);
    if (cover <= 0.004) {
        fragColor = vec4(0.0);
        return;
    }

    float e = max(ubuf.bevel * 0.5, 1.0);
    float hC = height(px);
    vec2 hGrad = vec2(height(px + vec2(e, 0.0)) - height(px - vec2(e, 0.0)),
                      height(px + vec2(0.0, e)) - height(px - vec2(0.0, e))) / (2.0 * e);
    hGrad *= ubuf.bevel;                                       // ~ slope per bevel width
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
