#version 440
// Liquid Glass for the SDDM greeter: a rounded lens over the (blurred) wallpaper. The rim refracts the backdrop
// towards the inside of the shape, the body is blurred and tinted, and a soft specular line runs along the edge.
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 size;       // lens size in pixels
    vec2 srcOrigin;  // lens top-left inside the source texture, in pixels
    vec2 srcSize;    // source texture size in pixels
    float radius;    // corner radius in pixels
    float bezel;     // width of the refracting band in pixels
    float strength;  // maximum displacement in pixels
    float blur;      // blur radius in pixels
    vec4 tint;       // rgb + strength
} ubuf;

layout(binding = 1) uniform sampler2D src;

float sdRoundBox(vec2 p, vec2 hs, float r) {
    vec2 q = abs(p) - hs + r;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

vec3 sampleSrc(vec2 px) {
    return texture(src, clamp(px / ubuf.srcSize, vec2(0.001), vec2(0.999))).rgb;
}

vec3 blurred(vec2 px, float radius) {
    vec3 sum = vec3(0.0);
    float total = 0.0;
    const int N = 32;
    // Rotating the pattern per pixel turns the sampling pattern into fine grain the eye does not read.
    float rot = 6.2831853 * fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    for (int i = 0; i < N; ++i) {
        float a = float(i) * 2.399963 + rot;      // golden angle
        float r = sqrt((float(i) + 0.5) / float(N)) * radius;
        sum += sampleSrc(px + vec2(cos(a), sin(a)) * r);
        total += 1.0;
    }
    return sum / total;
}

void main() {
    vec2 p = (qt_TexCoord0 - 0.5) * ubuf.size;
    float r = min(ubuf.radius, min(ubuf.size.x, ubuf.size.y) * 0.5);
    float d = sdRoundBox(p, ubuf.size * 0.5, r);
    float alpha = clamp(0.5 - d, 0.0, 1.0);
    if (alpha <= 0.0) {
        fragColor = vec4(0.0);
        return;
    }

    // Outward normal from the distance field.
    vec2 e = vec2(1.0, 0.0);
    vec2 n = normalize(vec2(
        sdRoundBox(p + e.xy, ubuf.size * 0.5, r) - sdRoundBox(p - e.xy, ubuf.size * 0.5, r),
        sdRoundBox(p + e.yx, ubuf.size * 0.5, r) - sdRoundBox(p - e.yx, ubuf.size * 0.5, r)) + 1e-5);

    float depth = max(-d, 0.0);
    float t = clamp(1.0 - depth / max(ubuf.bezel, 1.0), 0.0, 1.0);   // 1 at the rim, 0 in the body
    float lens = 1.0 - sqrt(max(1.0 - t * t, 0.0));                   // convex squircle profile
    vec2 shift = n * ubuf.strength * lens;

    vec2 px = ubuf.srcOrigin + (qt_TexCoord0 * ubuf.size) + shift;
    vec3 col = blurred(px, ubuf.blur);

    // Slight saturation and lift, the way glass over a photo looks.
    float lum = dot(col, vec3(0.299, 0.587, 0.114));
    col = mix(vec3(lum), col, 1.10) * 1.10;
    col = mix(col, ubuf.tint.rgb, ubuf.tint.a);

    // Edge light: bright where the rim faces the light (top-left), a weaker echo on the opposite side.
    vec2 light = normalize(vec2(-0.55, -0.83));
    float facing = dot(n, light);
    float rim = pow(t, 5.0);
    float spec = rim * (0.28 + 0.9 * max(facing, 0.0) + 0.35 * max(-facing, 0.0));
    float hairline = smoothstep(1.6, 0.0, depth) * (0.25 + 0.35 * max(facing, 0.0));
    col += vec3(spec * 0.55 + hairline * 0.5);

    fragColor = vec4(col, 1.0) * alpha * ubuf.qt_Opacity;
}
