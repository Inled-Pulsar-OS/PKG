#version 440
// Liquid Glass lettering: the glyph shapes (alpha of `mask`) are filled with the blurred, refracted backdrop,
// frosted towards white, with a lit rim along the strokes.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 size;       // item size in pixels
    vec2 srcOrigin;  // item top-left inside the backdrop texture, in pixels
    vec2 srcSize;    // backdrop texture size in pixels
    float blur;      // backdrop blur radius in pixels
    float frost;     // 0..1 amount of white mixed into the fill
} ubuf;

layout(binding = 1) uniform sampler2D source;   // the label itself (layer texture)
layout(binding = 2) uniform sampler2D src;      // blurred backdrop

float maskAt(vec2 px) { return texture(source, px / ubuf.size).a; }

vec3 backdrop(vec2 px) {
    return texture(src, clamp((ubuf.srcOrigin + px) / ubuf.srcSize, vec2(0.001), vec2(0.999))).rgb;
}

vec3 blurredBackdrop(vec2 px, float radius) {
    vec3 sum = vec3(0.0);
    const int N = 16;
    for (int i = 0; i < N; ++i) {
        float a = float(i) * 2.399963;
        float r = sqrt((float(i) + 0.5) / float(N)) * radius;
        sum += backdrop(px + vec2(cos(a), sin(a)) * r);
    }
    return sum / float(N);
}

void main() {
    vec2 px = qt_TexCoord0 * ubuf.size;
    float a = maskAt(px);
    if (a <= 0.003) {
        fragColor = vec4(0.0);
        return;
    }

    // Stroke "height" from the softened mask; its gradient points out of the glyph.
    float d = 3.0;
    float cx1 = maskAt(px + vec2(d, 0.0)) + maskAt(px + vec2(d * 2.0, 0.0)) * 0.5;
    float cx0 = maskAt(px - vec2(d, 0.0)) + maskAt(px - vec2(d * 2.0, 0.0)) * 0.5;
    float cy1 = maskAt(px + vec2(0.0, d)) + maskAt(px + vec2(0.0, d * 2.0)) * 0.5;
    float cy0 = maskAt(px - vec2(0.0, d)) + maskAt(px - vec2(0.0, d * 2.0)) * 0.5;
    vec2 g = vec2(cx0 - cx1, cy0 - cy1);          // points towards the glyph interior
    float edge = clamp(length(g) * 0.9, 0.0, 1.0);
    vec2 n = g / (length(g) + 1e-4);

    vec3 col = blurredBackdrop(px - n * edge * 9.0, ubuf.blur);   // refraction pulls content in at the rim
    float lum = dot(col, vec3(0.299, 0.587, 0.114));
    col = mix(vec3(lum), col, 1.0) * 1.25;
    col = mix(col, vec3(1.0), ubuf.frost);

    vec2 light = normalize(vec2(-0.5, -0.85));
    float facing = dot(-n, light);                  // rim facing the light is brighter
    col += vec3(edge * (0.10 + 0.55 * max(facing, 0.0)));
    col -= vec3(edge * 0.22 * max(-facing, 0.0));   // shade on the far side keeps the letters readable

    fragColor = vec4(clamp(col, 0.0, 1.0), 1.0) * (a * ubuf.qt_Opacity);
}
