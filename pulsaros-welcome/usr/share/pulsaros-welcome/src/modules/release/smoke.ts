/**
 * Rising vapour rendered on a single WebGL quad (ported from the Pulsar OS 2.0 site).
 *
 * Domain-warped fBm noise enters from the left and drifts across the numerals.
 * Additive, premultiplied output so it composites over black.
 * Returns a `dispose` function, or null when WebGL is unavailable.
 */

const VERTEX_SHADER = `
attribute vec2 aPosition;
void main() {
  gl_Position = vec4(aPosition, 0.0, 1.0);
}
`;

const FRAGMENT_SHADER = `
#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif

uniform vec2 uResolution;
uniform float uTime;
uniform float uIntensity;

float hash(vec2 p) {
  p = fract(p * vec2(123.34, 456.21));
  p += dot(p, p + 45.32);
  return fract(p.x * p.y);
}

float noise(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  vec2 u = f * f * (3.0 - 2.0 * f);
  float a = hash(i);
  float b = hash(i + vec2(1.0, 0.0));
  float c = hash(i + vec2(0.0, 1.0));
  float d = hash(i + vec2(1.0, 1.0));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

float fbm(vec2 p) {
  float value = 0.0;
  float amplitude = 0.5;
  for (int i = 0; i < 3; i++) {
    value += amplitude * noise(p);
    p = p * 2.03 + vec2(11.7, 7.3);
    amplitude *= 0.5;
  }
  return value;
}

void main() {
  float scale = min(uResolution.x, uResolution.y);
  vec2 uv = (gl_FragCoord.xy - 0.5 * uResolution) / scale;
  float halfWidth = 0.5 * uResolution.x / scale;
  float t = uTime * 0.06;

  vec2 p = vec2((uv.x + halfWidth) * 1.25, (uv.y + 0.08 - uv.x * 0.06) * 2.1);
  p.x -= t * 2.6;
  p.y += sin(p.x * 0.55 + t * 0.6) * 0.18;

  float warpX = fbm(p * 1.5 + vec2(0.0, t * 0.5));
  float warpY = fbm(p * 2.2 + vec2(warpX * 1.4, -t * 0.8) + 4.3);
  vec2 q = p + vec2(warpX - 0.5, warpY - 0.5) * 1.3;

  float smoke = fbm(q * 2.0 + vec2(0.0, t * 0.7));
  smoke = smoothstep(0.36, 0.88, smoke);

  float spread = clamp((uv.x + halfWidth) / (2.0 * halfWidth), 0.0, 1.0);
  float width = 0.22 + 0.78 * spread;
  float vertical = smoothstep(width, width * 0.05, abs(uv.y + 0.05 - uv.x * 0.08));
  smoke *= 0.25 + 0.75 * vertical;

  smoke *= smoothstep(-halfWidth, -halfWidth + 0.18, uv.x);

  float flicker = 0.9 + 0.1 * sin(uTime * 0.9 + uv.x * 2.0);
  float alpha = clamp(smoke * 1.25 * flicker * uIntensity, 0.0, 1.0);

  vec3 color = mix(vec3(0.62, 0.68, 0.82), vec3(1.0), alpha);
  gl_FragColor = vec4(color * alpha, alpha);
}
`;

/** Internal resolution relative to CSS pixels. The vapour is soft, so a low scale is invisible; it is lowered further when frames are slow (software GL). */
const START_SCALE = 0.55;
const MIN_SCALE = 0.2;
const TARGET_FRAME_MS = 33;
const SLOW_FRAME_MS = 70;
const GIVE_UP_FRAME_MS = 220;

function compile(gl: WebGLRenderingContext, type: number, source: string): WebGLShader | null {
  const shader = gl.createShader(type);
  if (!shader) return null;
  gl.shaderSource(shader, source);
  gl.compileShader(shader);
  if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) {
    console.warn("[smoke] shader compile error", gl.getShaderInfoLog(shader));
    gl.deleteShader(shader);
    return null;
  }
  return shader;
}

function program(gl: WebGLRenderingContext): WebGLProgram | null {
  const vertex = compile(gl, gl.VERTEX_SHADER, VERTEX_SHADER);
  const fragment = compile(gl, gl.FRAGMENT_SHADER, FRAGMENT_SHADER);
  if (!vertex || !fragment) return null;
  const pipeline = gl.createProgram();
  if (!pipeline) return null;
  gl.attachShader(pipeline, vertex);
  gl.attachShader(pipeline, fragment);
  gl.linkProgram(pipeline);
  gl.deleteShader(vertex);
  gl.deleteShader(fragment);
  if (!gl.getProgramParameter(pipeline, gl.LINK_STATUS)) {
    console.warn("[smoke] program link error", gl.getProgramInfoLog(pipeline));
    gl.deleteProgram(pipeline);
    return null;
  }
  return pipeline;
}

export interface SmokeOptions {
  intensity?: number;
  /** Draw a single still frame instead of animating. */
  still?: boolean;
  /** Called when WebGL is lost or far too slow to be useful, so the caller can show a cheap CSS vapour instead. */
  onFail?: () => void;
}

export function mountSmoke(canvas: HTMLCanvasElement, options: SmokeOptions = {}): (() => void) | null {
  const gl = canvas.getContext("webgl", {
    alpha: true,
    antialias: false,
    premultipliedAlpha: true,
    powerPreference: "low-power",
  }) as WebGLRenderingContext | null;
  if (!gl) return null;

  const pipeline = program(gl);
  if (!pipeline) return null;

  const buffer = gl.createBuffer();
  gl.bindBuffer(gl.ARRAY_BUFFER, buffer);
  gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 1, -1, -1, 1, 1, 1]), gl.STATIC_DRAW);
  gl.useProgram(pipeline);

  const position = gl.getAttribLocation(pipeline, "aPosition");
  gl.enableVertexAttribArray(position);
  gl.vertexAttribPointer(position, 2, gl.FLOAT, false, 0, 0);

  const uResolution = gl.getUniformLocation(pipeline, "uResolution");
  const uTime = gl.getUniformLocation(pipeline, "uTime");
  const uIntensity = gl.getUniformLocation(pipeline, "uIntensity");

  gl.enable(gl.BLEND);
  gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
  gl.clearColor(0, 0, 0, 0);

  const intensity = options.intensity ?? 0.9;
  const startedAt = performance.now();
  let frame = 0;
  let disposed = false;
  let scale = START_SCALE;
  let lastPaint = 0;
  let lastTick = 0;
  let avgMs = 0;
  let samples = 0;

  const resize = (): void => {
    const width = Math.round(canvas.clientWidth * scale);
    const height = Math.round(canvas.clientHeight * scale);
    if (width === 0 || height === 0) return;
    if (canvas.width === width && canvas.height === height) return;
    canvas.width = width;
    canvas.height = height;
    gl.viewport(0, 0, width, height);
  };

  const draw = (now: number): void => {
    if (disposed) return;
    resize();
    gl.clear(gl.COLOR_BUFFER_BIT);
    gl.uniform2f(uResolution, canvas.width, canvas.height);
    gl.uniform1f(uTime, (now - startedAt) / 1000);
    gl.uniform1f(uIntensity, intensity);
    gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  };

  const teardown = (): void => {
    disposed = true;
    cancelAnimationFrame(frame);
    document.removeEventListener("visibilitychange", onVisibility);
    window.removeEventListener("resize", onResize);
    canvas.removeEventListener("webglcontextlost", onLost);
    gl.deleteBuffer(buffer);
    gl.deleteProgram(pipeline);
  };

  const fail = (): void => {
    teardown();
    canvas.classList.remove("is-ready");
    options.onFail?.();
  };

  const onLost = (e: Event): void => {
    e.preventDefault();
    fail();
  };

  /** Adapt the internal resolution to how long frames really take (llvmpipe/VMs are 10-50x slower than a GPU). */
  const adapt = (now: number): void => {
    if (lastTick) {
      const dt = now - lastTick;
      avgMs = samples === 0 ? dt : avgMs * 0.8 + dt * 0.2;
      samples += 1;
      if (samples >= 8) {
        if (avgMs > GIVE_UP_FRAME_MS && scale <= MIN_SCALE + 0.001) {
          fail();
          return;
        }
        if (avgMs > SLOW_FRAME_MS && scale > MIN_SCALE) {
          scale = Math.max(MIN_SCALE, scale * 0.7);
          samples = 0;
        }
      }
    }
    lastTick = now;
  };

  const loop = (now: number): void => {
    if (disposed) return;
    frame = requestAnimationFrame(loop);
    if (now - lastPaint < TARGET_FRAME_MS - 2) return;
    lastPaint = now;
    draw(now);
    adapt(now);
  };

  const onVisibility = (): void => {
    cancelAnimationFrame(frame);
    if (!document.hidden && !options.still) frame = requestAnimationFrame(loop);
  };
  const onResize = (): void => {
    if (options.still) draw(performance.now());
  };

  document.addEventListener("visibilitychange", onVisibility);
  window.addEventListener("resize", onResize);
  canvas.addEventListener("webglcontextlost", onLost);

  if (options.still) draw(performance.now());
  else frame = requestAnimationFrame(loop);

  canvas.classList.add("is-ready");

  return () => {
    if (!disposed) teardown();
  };
}
