#include "shader_backdrop.hpp"

#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>

namespace neon85 {

namespace {

constexpr float kPi = 3.14159265359f;
constexpr size_t kMaxBatchVerts = 131072;

const char* kQuadVS = R"(#version 300 es
layout(location = 0) in vec2 aPos;
out vec2 vUv;
void main() {
  vUv = aPos * 0.5 + 0.5;
  gl_Position = vec4(aPos, 0.0, 1.0);
}
)";

const char* kBatchVS = R"(#version 300 es
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec4 aColor;
uniform vec2 uScreen;
out vec4 vColor;
void main() {
  vec2 ndc = (aPos / uScreen) * 2.0 - 1.0;
  ndc.y = -ndc.y;
  vColor = aColor;
  gl_Position = vec4(ndc, 0.0, 1.0);
}
)";

const char* kBatchFS = R"(#version 300 es
precision mediump float;
in vec4 vColor;
out vec4 fragColor;
void main() {
  fragColor = vColor;
}
)";

// 9-tap separable Gaussian blur with wide sigma coverage
const char* kBlurFS = R"(#version 300 es
precision mediump float;
in vec2 vUv;
uniform sampler2D uTex;
uniform vec2 uDir;
out vec4 fragColor;
void main() {
  vec4 sum = texture(uTex, vUv) * 0.2270270;
  sum += texture(uTex, vUv + uDir * 1.3846154) * 0.3162162;
  sum += texture(uTex, vUv - uDir * 1.3846154) * 0.3162162;
  sum += texture(uTex, vUv + uDir * 3.2307692) * 0.0702703;
  sum += texture(uTex, vUv - uDir * 3.2307692) * 0.0702703;
  fragColor = sum;
}
)";

// Smooth 9-tap tent upsample + CSS backdrop saturate(1.26) boost (zero 4x4 blockiness!)
const char* kUpsampleFS = R"(#version 300 es
precision mediump float;
in vec2 vUv;
uniform sampler2D uTex;
uniform vec2 uTexel;
out vec4 fragColor;
void main() {
  vec4 d = uTexel.xyxy * vec4(1.0, 1.0, -1.0, 0.0);
  vec3 c = texture(uTex, vUv).rgb * 0.25;
  c += texture(uTex, vUv + vec2( d.x, 0.0)).rgb * 0.125;
  c += texture(uTex, vUv + vec2(-d.x, 0.0)).rgb * 0.125;
  c += texture(uTex, vUv + vec2(0.0,  d.y)).rgb * 0.125;
  c += texture(uTex, vUv + vec2(0.0, -d.y)).rgb * 0.125;
  c += texture(uTex, vUv + vec2( d.x,  d.y)).rgb * 0.0625;
  c += texture(uTex, vUv + vec2(-d.x,  d.y)).rgb * 0.0625;
  c += texture(uTex, vUv + vec2( d.x, -d.y)).rgb * 0.0625;
  c += texture(uTex, vUv + vec2(-d.x, -d.y)).rgb * 0.0625;
  float luma = dot(c, vec3(0.299, 0.587, 0.114));
  c = clamp(mix(vec3(luma), c, 1.24), 0.0, 1.0);
  fragColor = vec4(c, 1.0);
}
)";

const char* kBackdropFS = R"(#version 300 es
precision highp float;
in vec2 vUv;

uniform vec2 uResolution;
uniform float uTime;
uniform int uStyleA;
uniform int uStyleB;
uniform float uMix;
uniform float uEco;
uniform float uScanlines;
uniform vec3 uPrimary;
uniform vec3 uSecondary;
uniform vec3 uAccent;
uniform vec3 uSkyTop;
uniform vec3 uSkyMid;
uniform vec3 uSkyHorizon;
uniform sampler2D uMatrixAtlas;

out vec4 fragColor;

float hash21(vec2 p) {
  p = fract(p * vec2(123.34, 456.21));
  p += dot(p, p + 45.32);
  return fract(p.x * p.y);
}

// Matches SkyGradientCanvas in SynthwaveBackdrop.tsx:
// Radial center (0.5*w, 0.62*h from top => vUv.y = 0.38), radius max(w,h)*0.72
vec3 skyRadial(vec2 uv) {
  float maxDim = max(uResolution.x, uResolution.y);
  vec2 delta = (uv - vec2(0.5, 0.38)) * uResolution;
  float dist = length(delta) / (maxDim * 0.72);
  vec3 c = mix(uSkyHorizon, uSkyMid, smoothstep(0.0, 0.45, dist));
  return mix(c, uSkyTop, smoothstep(0.45, 1.0, dist));
}

// Web FluidColorMeshCanvas radial cloud helper: 0.45 -> 0.14@48% -> 0.0
vec3 fluidCloud(vec2 uvPx, vec2 centerPx, float rad, vec3 col) {
  float d = clamp(length(uvPx - centerPx) / rad, 0.0, 1.0);
  float w = (d < 0.48)
              ? mix(0.45, 0.14, d / 0.48)
              : mix(0.14, 0.0, smoothstep(0.48, 1.0, d));
  return col * w;
}

vec3 screenBlend(vec3 base, vec3 top) {
  return 1.0 - (1.0 - base) * (1.0 - clamp(top, 0.0, 1.0));
}

// Crisp FreeType glyph atlas sampling for Matrix ("0185NEONX55<>+*#", 16 cells across)
float sampleMatrixAtlas(int id, vec2 cellUv) {
  vec2 guv = vec2(clamp(cellUv.x, 0.0, 1.0), clamp(1.0 - cellUv.y, 0.0, 1.0));
  float u = (float(id) + guv.x) / 16.0;
  return texture(uMatrixAtlas, vec2(u, guv.y)).r;
}

vec3 evalStyle(int style, vec2 uv, float t) {
  vec2 px = vec2(uv.x * uResolution.x, (1.0 - uv.y) * uResolution.y); // top-down pixel coords
  vec2 p = (uv - 0.5) * vec2(uResolution.x / uResolution.y, 1.0);
  vec3 col = skyRadial(uv);

  if (style == 0) {
    // 0: grid (Lưới 3D Outrun — exact bottom 22% horizon, centered ambient, 400x195 Outrun sun w/ static 11/5 stripes, CSS 44px 3D perspective grid)
    float horUv = 0.22; // bottom 22%
    float horPy = uResolution.y * (1.0 - horUv); // 561.6px

    // Ambient center glow (50%, 44% from top)
    vec2 ambD = (vec2(uv.x, 1.0 - uv.y) - vec2(0.5, 0.44)) / vec2(0.29, 0.21);
    float ambDist = length(ambD);
    float ambPrimary = smoothstep(1.0, 0.0, ambDist);
    col += uPrimary * (ambPrimary * ambPrimary * 0.24) + uSecondary * (smoothstep(0.95, 0.25, ambDist) * 0.08);

    if (uv.y >= horUv) {
      // Sun oval ambient glow behind sun (460x240 centered above horizon)
      vec2 glowDelta = vec2((px.x - uResolution.x * 0.5) / 240.0, (px.y - (horPy - 90.0)) / 135.0);
      float sunHalo = exp(-dot(glowDelta, glowDelta) * 1.45);
      col += uPrimary * (sunHalo * 0.36) + uAccent * (sunHalo * 0.14);

      // Semi-circular Outrun sun dome resting on horPy: width 400px (rx=200), height 195px (ry=195)
      float sdx = (px.x - uResolution.x * 0.5) / 200.0;
      float sdy = (horPy - px.y) / 195.0; // 0 at horizon -> 1 at top of sun
      if (sdy >= 0.0) {
        float sr = sqrt(sdx * sdx + sdy * sdy);
        float sunAlpha = smoothstep(1.005, 0.990, sr);
        if (sunAlpha > 0.001) {
          // Gradient top -> bottom: #fffbeb 0% -> primary 34% -> secondary 74% -> accent 100%
          float vTop = 1.0 - clamp(sdy, 0.0, 1.0); // 0 at sun peak, 1 at horizon
          vec3 sunCol = vec3(1.0, 0.984, 0.922);
          if (vTop < 0.34) {
            sunCol = mix(vec3(1.0, 0.984, 0.922), uPrimary, vTop / 0.34);
          } else if (vTop < 0.74) {
            sunCol = mix(uPrimary, uSecondary, (vTop - 0.34) / 0.40);
          } else {
            sunCol = mix(uSecondary, uAccent, (vTop - 0.74) / 0.26);
          }

          // Static horizontal stripe cutouts in bottom 45% of sun (11px solid, 5px gap)
          float stripeMask = 1.0;
          if (sdy <= 0.45) {
            float pyFromBot = horPy - px.y;
            float m = mod(pyFromBot, 16.0);
            stripeMask = 1.0 - smoothstep(10.5, 11.4, m);
            // Smooth top edge transition of the masked zone around 45%
            float zoneBlend = smoothstep(0.42, 0.46, sdy);
            stripeMask = mix(stripeMask, 1.0, zoneBlend);
          }
          col = mix(col, sunCol, sunAlpha * stripeMask * 0.96);
        }
      }
    } else {
      // Bottom 22% CSS perspective(360px) rotateX(75deg), background-size: 44px 44px, scroll 1.6s
      float depth = max(0.004, horUv - uv.y);
      float z = 0.22 / depth; // 1.0 at bottom screen edge (y=720), grows to inf at horizon
      float cellsPerHalfW = (uResolution.x * 0.5) / 44.0; // ~14.54 cells per half screen
      vec2 g = vec2((uv.x - 0.5) * 2.0 * cellsPerHalfW * (0.42 + 0.58 * z),
                    z * 2.85 + t / 1.6);
      vec2 fw = abs(fract(g - 0.5) - 0.5) / max(vec2(0.002), fwidth(g));
      float line = 1.0 - min(min(fw.x, fw.y), 1.0);
      // Top linear mask: transparent 0% -> black 28% of bottom height
      float maskTop = smoothstep(0.0, horUv * 0.28, depth);
      vec3 floorBase = mix(uSkyTop * 0.78, uSkyHorizon * 0.30, smoothstep(0.0, horUv, uv.y));
      col = mix(floorBase, uPrimary * 1.10, line * 0.78 * maskTop);
      // Downward 80px horizon glow
      col += uPrimary * exp(-depth * 24.0) * 0.36;
    }
  } else if (style == 1) {
    // 1: warp (SkyGradientCanvas + subtle center glow; 160 streaks in overlay)
    float cenGlow = exp(-length(p) * 3.0) * 0.26;
    col += mix(uPrimary, uSecondary, 0.5) * cenGlow;
  } else if (style == 2) {
    // 2: wave (SkyGradientCanvas + subtle low ambient; 4 low waves in overlay)
    col += uSecondary * exp(-abs(uv.y - 0.26) * 4.5) * 0.14;
  } else if (style == 3) {
    // 3: rain (SkyGradientCanvas + atmospheric horizon mist + bottom 16% wet street scanlines)
    float horUv = 0.16;
    if (uv.y >= horUv) {
      float mist = exp(-abs(uv.y - horUv) * 6.0);
      col += mix(uPrimary, uAccent, 0.5) * mist * 0.26;
    } else {
      // Bottom 16% wet street reflection: primary 0.22 -> secondary 0.16 -> #03071c 0.92
      float dStreet = (horUv - uv.y) / horUv; // 0 at top -> 1 at bottom
      vec3 stCol = mix(uPrimary * 0.30, uSecondary * 0.22, smoothstep(0.0, 0.45, dStreet));
      stCol = mix(stCol, vec3(0.012, 0.027, 0.110), smoothstep(0.45, 1.0, dStreet));
      float scan = step(0.83, fract(px.y / 6.0));
      col = mix(stCol, vec3(1.0), scan * 0.03 * (1.0 - dStreet));
    }
  } else if (style == 4) {
    // 4: aurora (3 smooth undulating curtains + bottom 16% shimmering lake)
    float horUv = 0.16;
    float w1 = 0.52 + (58.0 / uResolution.y) * sin(px.x * 0.0028 + t * 0.35)
                    + (58.0 * 0.4 / uResolution.y) * cos(px.x * 0.0019 - t * 0.24);
    float w2 = 0.44 + (46.0 / uResolution.y) * sin(px.x * 0.0036 - t * 0.28 + 1.7)
                    + (46.0 * 0.4 / uResolution.y) * cos(px.x * 0.0024 + t * 0.20);
    float w3 = 0.59 + (66.0 / uResolution.y) * sin(px.x * 0.0022 + t * 0.42 + 3.4)
                    + (66.0 * 0.4 / uResolution.y) * cos(px.x * 0.0015 - t * 0.30);
    float stria = 0.68 + 0.32 * sin(px.x * 0.042 + sin(px.x * 0.006 + t * 0.4) * 2.5 + t * 0.8);

    if (uv.y >= horUv) {
      float a1 = exp(-pow((uv.y - w1) * 5.2, 2.0)) * smoothstep(w1 - 0.10, w1 + 0.05, uv.y);
      float a2 = exp(-pow((uv.y - w2) * 5.5, 2.0)) * smoothstep(w2 - 0.09, w2 + 0.05, uv.y);
      float a3 = exp(-pow((uv.y - w3) * 4.8, 2.0)) * smoothstep(w3 - 0.11, w3 + 0.05, uv.y);
      col += uPrimary * (a1 * 0.52 * stria);
      col += uAccent  * (a2 * 0.48 * stria);
      col += uSecondary * (a3 * 0.42 * stria);
    } else {
      // Bottom 16% rippling lake reflection
      float dLake = (horUv - uv.y) / horUv;
      float waveShift = sin(uv.y * 120.0 + t * 2.6) * 0.015;
      float rY = horUv + (horUv - uv.y) * 2.2 + waveShift;
      float r1 = exp(-pow((rY - w1) * 4.5, 2.0));
      float r2 = exp(-pow((rY - w2) * 4.8, 2.0));
      float r3 = exp(-pow((rY - w3) * 4.2, 2.0));
      vec3 lakeBase = mix(uSkyHorizon * 0.40, vec3(0.008, 0.016, 0.075), dLake);
      float shimmer = 0.65 + 0.35 * sin(px.x * 0.08 + t * 2.4 + px.y * 0.45);
      col = lakeBase + (uPrimary * r1 + uAccent * r2 + uSecondary * r3) * (0.28 * shimmer * (1.0 - dLake * 0.6));
    }
  } else if (style == 5) {
    // 5: fluid (Exact FluidColorMeshCanvas: rotating linear gradient + 8 smooth radial clouds in screen blend)
    float angle = t * 0.08;
    vec2 dir = vec2(cos(angle), sin(angle));
    float gt = clamp(dot(uv - 0.5, dir) + 0.5, 0.0, 1.0);
    vec3 darkMid = mix(uSkyTop, uSkyMid, 0.48);
    col = (gt < 0.52) ? mix(uSkyTop, darkMid, gt / 0.52) : mix(darkMid, uSkyHorizon, (gt - 0.52) / 0.48);

    float minDim = min(uResolution.x, uResolution.y);
    vec3 toneMix1 = mix(uPrimary, uSecondary, 0.5);
    vec3 toneMix2 = mix(uSecondary, uAccent, 0.5);

    vec3 cAccum = vec3(0.0);
    // 8 clouds matching FluidColorMeshCanvas verbatim
    cAccum = screenBlend(cAccum, fluidCloud(px, vec2((0.20 + 0.24 * sin(t * 0.28 + 0.0)) * uResolution.x, (0.25 + 0.22 * cos(t * 0.22 + 0.0)) * uResolution.y), minDim * 0.62, uPrimary));
    cAccum = screenBlend(cAccum, fluidCloud(px, vec2((0.80 + 0.22 * sin(t * 0.24 + 1.4)) * uResolution.x, (0.30 + 0.26 * cos(t * 0.31 + 1.4)) * uResolution.y), minDim * 0.58, uSecondary));
    cAccum = screenBlend(cAccum, fluidCloud(px, vec2((0.50 + 0.30 * sin(t * 0.19 + 2.8)) * uResolution.x, (0.76 + 0.18 * cos(t * 0.27 + 2.8)) * uResolution.y), minDim * 0.65, uAccent));
    cAccum = screenBlend(cAccum, fluidCloud(px, vec2((0.18 + 0.26 * sin(t * 0.32 + 4.1)) * uResolution.x, (0.72 + 0.20 * cos(t * 0.21 + 4.1)) * uResolution.y), minDim * 0.54, toneMix1));
    cAccum = screenBlend(cAccum, fluidCloud(px, vec2((0.82 + 0.20 * sin(t * 0.26 + 5.2)) * uResolution.x, (0.70 + 0.22 * cos(t * 0.25 + 5.2)) * uResolution.y), minDim * 0.52, toneMix2));
    cAccum = screenBlend(cAccum, fluidCloud(px, vec2((0.46 + 0.28 * sin(t * 0.35 + 1.9)) * uResolution.x, (0.22 + 0.20 * cos(t * 0.29 + 1.9)) * uResolution.y), minDim * 0.48, uAccent));
    cAccum = screenBlend(cAccum, fluidCloud(px, vec2((0.64 + 0.24 * sin(t * 0.22 + 3.6)) * uResolution.x, (0.50 + 0.24 * cos(t * 0.30 + 3.6)) * uResolution.y), minDim * 0.50, uPrimary));
    cAccum = screenBlend(cAccum, fluidCloud(px, vec2((0.32 + 0.25 * sin(t * 0.29 + 0.7)) * uResolution.x, (0.48 + 0.22 * cos(t * 0.24 + 0.7)) * uResolution.y), minDim * 0.46, uSecondary));

    col = screenBlend(col, cAccum);
    // CSS contrast(1.06) saturate(1.35) feel
    col = clamp((col - 0.5) * 1.06 + 0.5, 0.0, 1.0);
    float flLuma = dot(col, vec3(0.299, 0.587, 0.114));
    col = clamp(mix(vec3(flLuma), col, 1.32), 0.0, 1.0);
  } else if (style == 6) {
    // 6: ribbon (SkyGradient + 2 soft radial glows matching SilkyRibbonCanvas; 24+18 strands in overlay)
    float g1 = exp(-dot((px - vec2(uResolution.x * 0.34, uResolution.y * 0.56)) / (min(uResolution.x, uResolution.y) * 0.38),
                        (px - vec2(uResolution.x * 0.34, uResolution.y * 0.56)) / (min(uResolution.x, uResolution.y) * 0.38)) * 1.4);
    float g2 = exp(-dot((px - vec2(uResolution.x * 0.74, uResolution.y * 0.36)) / (min(uResolution.x, uResolution.y) * 0.34),
                        (px - vec2(uResolution.x * 0.74, uResolution.y * 0.36)) / (min(uResolution.x, uResolution.y) * 0.34)) * 1.4);
    col = screenBlend(col, uPrimary * (g1 * 0.18) + uAccent * (g2 * 0.14));
  } else if (style == 7) {
    // 7: bubbles (SkyGradient + 3 soft ambient blobs + 4 dreamy soft blurred bgOrbs)
    float minD = min(uResolution.x, uResolution.y);
    float a1 = exp(-pow(length(px - vec2(uResolution.x * 0.25, uResolution.y * 0.35)) / (minD * 0.32), 2.0));
    float a2 = exp(-pow(length(px - vec2(uResolution.x * 0.75, uResolution.y * 0.65)) / (minD * 0.36), 2.0));
    float a3 = exp(-pow(length(px - vec2(uResolution.x * 0.50, uResolution.y * 0.50)) / (minD * 0.28), 2.0));
    col = screenBlend(col, uPrimary * (a1 * 0.15) + uAccent * (a2 * 0.13) + uSecondary * (a3 * 0.10));

    // 4 soft blurred bgOrbs
    for (int i = 0; i < 4; ++i) {
      float fi = float(i);
      float bx = fract((fi * 0.37 + 0.12) + t * 0.008 * (1.0 + mod(fi, 2.0) * 0.4)) * uResolution.x;
      float by = fract((fi * 0.43 + 0.18) - t * 0.007 * (1.0 + mod(fi, 3.0) * 0.3)) * uResolution.y;
      float r = 72.0 + mod(fi, 3.0) * 26.0;
      float orb = exp(-pow(length(px - vec2(bx, by)) / r, 2.0));
      vec3 oc = (i == 0 || i == 3) ? uPrimary : ((i == 1) ? uAccent : uSecondary);
      col = screenBlend(col, oc * (orb * 0.16));
    }
  } else if (style == 8) {
    // 8: matrix (Exact MatrixCanvas: 26px cols, 20px rows, crisp FreeType glyph atlas, 9-char trail fade, #e0e7ff head)
    col = skyRadial(uv) * 0.90;
    float colW = 26.0;
    float rowH = 20.0;
    float cols = floor(uResolution.x / colW);
    float rows = floor(uResolution.y / rowH);
    vec2 grid = vec2(px.x / colW, px.y / rowH);
    vec2 cell = floor(grid);
    vec2 cellUv = fract(grid);

    if (cell.x >= 0.0 && cell.x < cols) {
      float colSpeed = (0.65 + fract(sin(cell.x * 12.9898) * 43758.5453) * 0.75) * 4.5;
      float colInit = fract(sin(cell.x * 78.233) * 19341.123) * (rows + 14.0);
      float headRow = mod(t * colSpeed + colInit, rows + 14.0);
      float distBehind = headRow - cell.y;
      float trailLen = 9.0;

      if (distBehind >= 0.0 && distBehind <= trailLen) {
        int chIdx = int(mod(cell.x * 7.0 + cell.y * 3.0 + floor(t * 2.2), 16.0));
        float glyph = sampleMatrixAtlas(chIdx, cellUv);
        if (glyph > 0.02) {
          if (distBehind < 1.0) {
            col += vec3(0.878, 0.906, 1.0) * (glyph * 0.65);
          } else {
            float alpha = max(0.0, 1.0 - distBehind / trailLen);
            float fade = 0.42 * pow(alpha, 1.3);
            vec3 gcol = (mod(cell.x, 3.0) < 0.5) ? uAccent : uPrimary;
            col += gcol * (glyph * fade);
          }
        }
      }
    }
  } else if (style == 9) {
    // 9: highway (Sky gradient #03071c -> skyMid -> skyHorizon with horizonY = 0.54; road/lamps/trees in overlay)
    float horPy = uResolution.y * 0.54;
    if (px.y <= horPy) {
      float st = clamp(px.y / horPy, 0.0, 1.0);
      col = (st < 0.55) ? mix(vec3(0.012, 0.027, 0.110), uSkyMid, st / 0.55)
                        : mix(uSkyMid, uSkyHorizon, (st - 0.55) / 0.45);
      // Warm horizon atmospheric glow
      float hGlow = exp(-pow(abs(px.y - horPy) / (uResolution.y * 0.12), 2.0));
      col += mix(uSecondary, uPrimary, 0.45) * (hGlow * 0.34);
    } else {
      col = mix(uSkyTop * 0.88, vec3(0.016, 0.027, 0.090), smoothstep(horPy, uResolution.y, px.y));
    }
  } else if (style == 10) {
    // 10: tunnel (deep space sky + subtle central depth glow centered at cy=0.48h)
    vec2 tDelta = (px - vec2(uResolution.x * 0.5, uResolution.y * 0.48)) / uResolution.y;
    col += mix(uPrimary, uSecondary, 0.5) * (exp(-length(tDelta) * 4.0) * 0.24);
  } else if (style == 11) {
    // 11: fireflies (Exact deep indigo forest twilight gradient + mist)
    float st = clamp(px.y / uResolution.y, 0.0, 1.0);
    col = (st < 0.55) ? mix(vec3(0.008, 0.020, 0.094), vec3(0.027, 0.063, 0.212), st / 0.55)
                      : mix(vec3(0.027, 0.063, 0.212), vec3(0.051, 0.086, 0.259), (st - 0.55) / 0.45);
    float mist = smoothstep(uResolution.y * 0.68, uResolution.y, px.y);
    col = mix(col, mix(vec3(0.051, 0.086, 0.259), uSkyMid, 0.4), mist * 0.45);
  } else if (style == 12) {
    // 12: prism (SkyGradient + subtle cosmic refraction ambient)
    col += mix(uPrimary, uAccent, 0.5) * exp(-length(p) * 2.5) * 0.18;
  } else {
    // 13: void (Exact SkyGradientCanvas + subtle center breath + 6 slow drifting ambient patches + bottom 22% hairline)
    float breath = 0.88 + 0.12 * sin(t * 0.45);
    float ambDist = length((vec2(uv.x, 1.0 - uv.y) - vec2(0.5, 0.44)) / vec2(0.29, 0.21));
    col += uPrimary * (smoothstep(1.0, 0.0, ambDist) * 0.15 * breath)
         + uSecondary * (smoothstep(0.95, 0.25, ambDist) * 0.07 * breath);

    for (int i = 0; i < 6; ++i) {
      float fi = float(i);
      vec2 cp = vec2(
          (0.18 + 0.64 * fract(fi * 0.618 + 0.1) + 0.06 * sin(t * 0.18 + fi * 1.3)) * uResolution.x,
          (0.20 + 0.60 * fract(fi * 0.382 + 0.15) + 0.05 * cos(t * 0.15 + fi * 1.7)) * uResolution.y);
      float rad = 110.0 + mod(fi, 3.0) * 45.0;
      float pGlow = exp(-pow(length(px - cp) / rad, 2.0));
      vec3 pc = (i % 2 == 0) ? uPrimary : uSecondary;
      col += pc * (pGlow * 0.085);
    }

    // Subtle hairline at bottom 22% (y = 0.78 * h) matching SynthwaveBackdrop.tsx
    float lineDist = abs(px.y - uResolution.y * 0.78);
    float hFade = 1.0 - smoothstep(0.0, 0.5, abs(uv.x - 0.5));
    col += vec3(0.39, 0.40, 0.95) * (exp(-lineDist * 1.8) * 0.22 * hFade);
  }

  if (uEco > 0.5) col *= 0.86;
  return clamp(col, 0.0, 1.0);
}

void main() {
  float t = (uEco > 0.5) ? (uTime * 0.15) : uTime;
  vec3 cA = evalStyle(uStyleA, vUv, t);
  if (uMix < 0.999 && uStyleA != uStyleB) {
    vec3 cB = evalStyle(uStyleB, vUv, t);
    cA = mix(cB, cA, clamp(uMix, 0.0, 1.0));
  }
  fragColor = vec4(cA, 1.0);
}
)";

GLuint CompileShader(GLenum type, const char* src) {
  GLuint sh = glCreateShader(type);
  glShaderSource(sh, 1, &src, nullptr);
  glCompileShader(sh);
  GLint ok = 0;
  glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    char log[1024];
    glGetShaderInfoLog(sh, sizeof(log), nullptr, log);
    std::fprintf(stderr, "Backdrop shader error: %s\n", log);
    glDeleteShader(sh);
    return 0;
  }
  return sh;
}

GLuint LinkProgram(const char* vsSrc, const char* fsSrc) {
  GLuint vs = CompileShader(GL_VERTEX_SHADER, vsSrc);
  GLuint fs = CompileShader(GL_FRAGMENT_SHADER, fsSrc);
  if (!vs || !fs) return 0;
  GLuint prog = glCreateProgram();
  glAttachShader(prog, vs);
  glAttachShader(prog, fs);
  glLinkProgram(prog);
  glDeleteShader(vs);
  glDeleteShader(fs);
  GLint ok = 0;
  glGetProgramiv(prog, GL_LINK_STATUS, &ok);
  if (!ok) {
    char log[1024];
    glGetProgramInfoLog(prog, sizeof(log), nullptr, log);
    std::fprintf(stderr, "Backdrop link error: %s\n", log);
    glDeleteProgram(prog);
    return 0;
  }
  return prog;
}

void CreateRenderTarget(int w, int h, GLuint& fbo, GLuint& tex) {
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

bool FileExists(const std::string& p) {
  struct stat st {};
  return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

float Frac01(float x) {
  float f = x - std::floor(x);
  return f < 0.0f ? f + 1.0f : f;
}

} // namespace

ShaderBackdrop::~ShaderBackdrop() { Shutdown(); }

void ShaderBackdrop::InitMatrixAtlas(const std::string& fontSearchDir) {
  // 16 characters across in 32x48 cells => 512x48 GL_R8 texture
  static const char* kChars = "0185NEONX55<>+*#";
  constexpr int kCellW = 32;
  constexpr int kCellH = 48;
  constexpr int kAtlasW = kCellW * 16;
  constexpr int kAtlasH = kCellH;
  std::vector<uint8_t> atlas(kAtlasW * kAtlasH, 0);

  FT_Library ft = nullptr;
  FT_Face face = nullptr;
  if (FT_Init_FreeType(&ft) == 0) {
    const std::string candidates[] = {
        fontSearchDir + "/ChakraPetch-Bold.ttf",
        fontSearchDir + "/NotoSans-Bold.ttf",
        fontSearchDir + "/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
    };
    for (const auto& p : candidates) {
      if (FileExists(p) && FT_New_Face(ft, p.c_str(), 0, &face) == 0) break;
    }
    if (face) {
      FT_Set_Pixel_Sizes(face, 0, 30);
      for (int idx = 0; idx < 16; ++idx) {
        if (FT_Load_Char(face, static_cast<unsigned char>(kChars[idx]), FT_LOAD_RENDER) == 0) {
          const FT_Bitmap& bm = face->glyph->bitmap;
          int ox = idx * kCellW + (kCellW - static_cast<int>(bm.width)) / 2;
          int oy = (kCellH - static_cast<int>(bm.rows)) / 2;
          for (unsigned r = 0; r < bm.rows; ++r) {
            int dy = oy + static_cast<int>(r);
            if (dy < 0 || dy >= kCellH) continue;
            for (unsigned c = 0; c < bm.width; ++c) {
              int dx = ox + static_cast<int>(c);
              if (dx < idx * kCellW || dx >= (idx + 1) * kCellW) continue;
              atlas[dy * kAtlasW + dx] = bm.buffer[r * bm.pitch + c];
            }
          }
        }
      }
      FT_Done_Face(face);
    }
    FT_Done_FreeType(ft);
  }

  glGenTextures(1, &matrixAtlasTex_);
  glBindTexture(GL_TEXTURE_2D, matrixAtlasTex_);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, kAtlasW, kAtlasH, 0, GL_RED, GL_UNSIGNED_BYTE, atlas.data());
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

bool ShaderBackdrop::Init(int width, int height, const std::string& fontSearchDir) {
  width_ = width;
  height_ = height;

  progBackdrop_ = LinkProgram(kQuadVS, kBackdropFS);
  progBlur_ = LinkProgram(kQuadVS, kBlurFS);
  progUpsample_ = LinkProgram(kQuadVS, kUpsampleFS);
  progBatch_ = LinkProgram(kBatchVS, kBatchFS);
  if (!progBackdrop_ || !progBlur_ || !progUpsample_ || !progBatch_) return false;

  InitMatrixAtlas(fontSearchDir);

  static const float kQuad[8] = {-1.f, -1.f, 1.f, -1.f, -1.f, 1.f, 1.f, 1.f};
  glGenVertexArrays(1, &vao_);
  glGenBuffers(1, &vbo_);
  glBindVertexArray(vao_);
  glBindBuffer(GL_ARRAY_BUFFER, vbo_);
  glBufferData(GL_ARRAY_BUFFER, sizeof(kQuad), kQuad, GL_STATIC_DRAW);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
  glBindVertexArray(0);

  glGenVertexArrays(1, &batchVao_);
  glGenBuffers(1, &batchVbo_);
  glBindVertexArray(batchVao_);
  glBindBuffer(GL_ARRAY_BUFFER, batchVbo_);
  glBufferData(GL_ARRAY_BUFFER, kMaxBatchVerts * sizeof(BatchVertex), nullptr, GL_DYNAMIC_DRAW);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(BatchVertex), reinterpret_cast<void*>(0));
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(BatchVertex), reinterpret_cast<void*>(2 * sizeof(float)));
  glBindVertexArray(0);

  CreateRenderTarget(width_, height_, mainFbo_, mainTex_);
  CreateRenderTarget(width_ / 2, height_ / 2, halfTempFbo_, halfTempTex_);
  CreateRenderTarget(width_ / 2, height_ / 2, halfCrispFbo_, halfCrispTex_);
  CreateRenderTarget(width_ / 2, height_ / 2, halfWideFbo_, halfWideTex_);
  CreateRenderTarget(width_ / 4, height_ / 4, blurFboA_, blurTexA_);
  CreateRenderTarget(width_ / 4, height_ / 4, blurFboB_, blurTexB_);

  uResolution_ = glGetUniformLocation(progBackdrop_, "uResolution");
  uTime_ = glGetUniformLocation(progBackdrop_, "uTime");
  uStyleA_ = glGetUniformLocation(progBackdrop_, "uStyleA");
  uStyleB_ = glGetUniformLocation(progBackdrop_, "uStyleB");
  uMix_ = glGetUniformLocation(progBackdrop_, "uMix");
  uEco_ = glGetUniformLocation(progBackdrop_, "uEco");
  uScanlines_ = glGetUniformLocation(progBackdrop_, "uScanlines");
  uPrimary_ = glGetUniformLocation(progBackdrop_, "uPrimary");
  uSecondary_ = glGetUniformLocation(progBackdrop_, "uSecondary");
  uAccent_ = glGetUniformLocation(progBackdrop_, "uAccent");
  uSkyTop_ = glGetUniformLocation(progBackdrop_, "uSkyTop");
  uSkyMid_ = glGetUniformLocation(progBackdrop_, "uSkyMid");
  uSkyHorizon_ = glGetUniformLocation(progBackdrop_, "uSkyHorizon");
  uMatrixAtlas_ = glGetUniformLocation(progBackdrop_, "uMatrixAtlas");

  uBlurTex_ = glGetUniformLocation(progBlur_, "uTex");
  uBlurDir_ = glGetUniformLocation(progBlur_, "uDir");
  uUpTex_ = glGetUniformLocation(progUpsample_, "uTex");
  uUpTexel_ = glGetUniformLocation(progUpsample_, "uTexel");
  uBatchScreen_ = glGetUniformLocation(progBatch_, "uScreen");
  return true;
}

void ShaderBackdrop::Shutdown() {
  if (progBackdrop_) glDeleteProgram(progBackdrop_);
  if (progBlur_) glDeleteProgram(progBlur_);
  if (progUpsample_) glDeleteProgram(progUpsample_);
  if (progBatch_) glDeleteProgram(progBatch_);
  if (vao_) glDeleteVertexArrays(1, &vao_);
  if (vbo_) glDeleteBuffers(1, &vbo_);
  if (batchVao_) glDeleteVertexArrays(1, &batchVao_);
  if (batchVbo_) glDeleteBuffers(1, &batchVbo_);
  if (matrixAtlasTex_) glDeleteTextures(1, &matrixAtlasTex_);
  if (mainFbo_) glDeleteFramebuffers(1, &mainFbo_);
  if (mainTex_) glDeleteTextures(1, &mainTex_);
  if (halfTempFbo_) glDeleteFramebuffers(1, &halfTempFbo_);
  if (halfTempTex_) glDeleteTextures(1, &halfTempTex_);
  if (halfCrispFbo_) glDeleteFramebuffers(1, &halfCrispFbo_);
  if (halfCrispTex_) glDeleteTextures(1, &halfCrispTex_);
  if (halfWideFbo_) glDeleteFramebuffers(1, &halfWideFbo_);
  if (halfWideTex_) glDeleteTextures(1, &halfWideTex_);
  if (blurFboA_) glDeleteFramebuffers(1, &blurFboA_);
  if (blurTexA_) glDeleteTextures(1, &blurTexA_);
  if (blurFboB_) glDeleteFramebuffers(1, &blurFboB_);
  if (blurTexB_) glDeleteTextures(1, &blurTexB_);
  progBackdrop_ = progBlur_ = progUpsample_ = progBatch_ = 0;
  vao_ = vbo_ = batchVao_ = batchVbo_ = matrixAtlasTex_ = 0;
  mainFbo_ = mainTex_ = halfTempFbo_ = halfTempTex_ = halfCrispFbo_ = halfCrispTex_ = 0;
  halfWideFbo_ = halfWideTex_ = blurFboA_ = blurTexA_ = blurFboB_ = blurTexB_ = 0;
}

void ShaderBackdrop::BatchTri(float x0, float y0, float x1, float y1, float x2, float y2,
                              float r, float g, float b, float a) {
  if (batchVerts_.size() + 3 > kMaxBatchVerts) return;
  batchVerts_.push_back({x0, y0, r, g, b, a});
  batchVerts_.push_back({x1, y1, r, g, b, a});
  batchVerts_.push_back({x2, y2, r, g, b, a});
}

void ShaderBackdrop::BatchQuadGrad(float x0, float y0, float r0, float g0, float b0, float a0,
                                   float x1, float y1, float r1, float g1, float b1, float a1,
                                   float x2, float y2, float r2, float g2, float b2, float a2,
                                   float x3, float y3, float r3, float g3, float b3, float a3) {
  if (batchVerts_.size() + 6 > kMaxBatchVerts) return;
  batchVerts_.push_back({x0, y0, r0, g0, b0, a0});
  batchVerts_.push_back({x1, y1, r1, g1, b1, a1});
  batchVerts_.push_back({x2, y2, r2, g2, b2, a2});
  batchVerts_.push_back({x0, y0, r0, g0, b0, a0});
  batchVerts_.push_back({x2, y2, r2, g2, b2, a2});
  batchVerts_.push_back({x3, y3, r3, g3, b3, a3});
}

void ShaderBackdrop::BatchRect(float x, float y, float w, float h, float r, float g, float b, float a) {
  BatchTri(x, y, x + w, y, x + w, y + h, r, g, b, a);
  BatchTri(x, y, x + w, y + h, x, y + h, r, g, b, a);
}

void ShaderBackdrop::BatchRectVGrad(float x, float y, float w, float h,
                                    float rTop, float gTop, float bTop, float aTop,
                                    float rBot, float gBot, float bBot, float aBot) {
  BatchQuadGrad(x, y, rTop, gTop, bTop, aTop,
                x + w, y, rTop, gTop, bTop, aTop,
                x + w, y + h, rBot, gBot, bBot, aBot,
                x, y + h, rBot, gBot, bBot, aBot);
}

void ShaderBackdrop::BatchLine(float x1, float y1, float x2, float y2, float thickness,
                               float r, float g, float b, float a) {
  float dx = x2 - x1;
  float dy = y2 - y1;
  float len = std::sqrt(dx * dx + dy * dy);
  if (len < 0.01f) return;
  float nx = (-dy / len) * (thickness * 0.5f);
  float ny = (dx / len) * (thickness * 0.5f);
  BatchTri(x1 - nx, y1 - ny, x1 + nx, y1 + ny, x2 + nx, y2 + ny, r, g, b, a);
  BatchTri(x1 - nx, y1 - ny, x2 + nx, y2 + ny, x2 - nx, y2 - ny, r, g, b, a);
}

// Smooth feather-edge Gaussian-approximated line stroke (center bright, feathered edge to 0)
void ShaderBackdrop::BatchLineGlow(float x1, float y1, float x2, float y2, float coreThick, float glowSpread,
                                   float r, float g, float b, float a) {
  float dx = x2 - x1;
  float dy = y2 - y1;
  float len = std::sqrt(dx * dx + dy * dy);
  if (len < 0.01f) return;
  float ux = -dy / len;
  float uy = dx / len;
  float hc = coreThick * 0.5f;
  float ho = hc + glowSpread;
  float hm = hc + glowSpread * 0.42f;
  float aMid = a * 0.36f;

  // Outer left feather (ho -> hm)
  BatchQuadGrad(x1 - ux * ho, y1 - uy * ho, r, g, b, 0.f,
                x1 - ux * hm, y1 - uy * hm, r, g, b, aMid,
                x2 - ux * hm, y2 - uy * hm, r, g, b, aMid,
                x2 - ux * ho, y2 - uy * ho, r, g, b, 0.f);
  // Inner left feather (hm -> hc)
  BatchQuadGrad(x1 - ux * hm, y1 - uy * hm, r, g, b, aMid,
                x1 - ux * hc, y1 - uy * hc, r, g, b, a,
                x2 - ux * hc, y2 - uy * hc, r, g, b, a,
                x2 - ux * hm, y2 - uy * hm, r, g, b, aMid);
  // Core strip (-hc -> +hc)
  BatchQuadGrad(x1 - ux * hc, y1 - uy * hc, r, g, b, a,
                x1 + ux * hc, y1 + uy * hc, r, g, b, a,
                x2 + ux * hc, y2 + uy * hc, r, g, b, a,
                x2 - ux * hc, y2 - uy * hc, r, g, b, a);
  // Inner right feather (hc -> hm)
  BatchQuadGrad(x1 + ux * hc, y1 + uy * hc, r, g, b, a,
                x1 + ux * hm, y1 + uy * hm, r, g, b, aMid,
                x2 + ux * hm, y2 + uy * hm, r, g, b, aMid,
                x2 + ux * hc, y2 + uy * hc, r, g, b, a);
  // Outer right feather (hm -> ho)
  BatchQuadGrad(x1 + ux * hm, y1 + uy * hm, r, g, b, aMid,
                x1 + ux * ho, y1 + uy * ho, r, g, b, 0.f,
                x2 + ux * ho, y2 + uy * ho, r, g, b, 0.f,
                x2 + ux * hm, y2 + uy * hm, r, g, b, aMid);
}

// Smooth Gaussian multi-ring radial glow (zero pointy conical peak!)
void ShaderBackdrop::BatchCircleGlow(float cx, float cy, float radius, float r, float g, float b,
                                     float aCenter, int segs) {
  if (radius <= 0.1f || aCenter <= 0.001f) return;
  float rMid = radius * 0.45f;
  float aMid = aCenter * 0.40f;
  for (int i = 0; i < segs; ++i) {
    float a0 = (static_cast<float>(i) / segs) * 2.0f * kPi;
    float a1 = (static_cast<float>(i + 1) / segs) * 2.0f * kPi;
    float c0 = std::cos(a0), s0 = std::sin(a0);
    float c1 = std::cos(a1), s1 = std::sin(a1);
    if (batchVerts_.size() + 9 > kMaxBatchVerts) return;
    // Inner disk 0 -> rMid
    batchVerts_.push_back({cx, cy, r, g, b, aCenter});
    batchVerts_.push_back({cx + c0 * rMid, cy + s0 * rMid, r, g, b, aMid});
    batchVerts_.push_back({cx + c1 * rMid, cy + s1 * rMid, r, g, b, aMid});
    // Outer ring rMid -> radius
    BatchQuadGrad(cx + c0 * rMid, cy + s0 * rMid, r, g, b, aMid,
                  cx + c0 * radius, cy + s0 * radius, r, g, b, 0.0f,
                  cx + c1 * radius, cy + s1 * radius, r, g, b, 0.0f,
                  cx + c1 * rMid, cy + s1 * rMid, r, g, b, aMid);
  }
}

// Optical bokeh lens circle: inner 0.06 -> 0.16@58% -> 0.52@78% -> 0@100% + hairline rim + highlight dot
void ShaderBackdrop::BatchBokehCircle(float cx, float cy, float radius, float r, float g, float b,
                                      float alpha, int segs) {
  if (radius <= 1.0f || alpha <= 0.002f) return;
  float r1 = radius * 0.58f;
  float r2 = radius * 0.78f;
  float a0 = alpha * 0.06f;
  float a1 = alpha * 0.16f;
  float a2 = alpha * 0.52f;
  float aRim = alpha * 0.36f;

  for (int i = 0; i < segs; ++i) {
    float ang0 = (static_cast<float>(i) / segs) * 2.0f * kPi;
    float ang1 = (static_cast<float>(i + 1) / segs) * 2.0f * kPi;
    float c0 = std::cos(ang0), s0 = std::sin(ang0);
    float c1 = std::cos(ang1), s1 = std::sin(ang1);

    // 0 -> r1
    BatchTri(cx, cy, cx + c0 * r1, cy + s0 * r1, cx + c1 * r1, cy + s1 * r1, r, g, b, 0.f);
    // Replace center vert alpha cleanly using QuadGrad ring tricks for crisp ramp:
    batchVerts_[batchVerts_.size() - 3].a = a0;
    batchVerts_[batchVerts_.size() - 2].a = a1;
    batchVerts_[batchVerts_.size() - 1].a = a1;

    // r1 -> r2
    BatchQuadGrad(cx + c0 * r1, cy + s0 * r1, r, g, b, a1,
                  cx + c0 * r2, cy + s0 * r2, r, g, b, a2,
                  cx + c1 * r2, cy + s1 * r2, r, g, b, a2,
                  cx + c1 * r1, cy + s1 * r1, r, g, b, a1);
    // r2 -> radius
    BatchQuadGrad(cx + c0 * r2, cy + s0 * r2, r, g, b, a2,
                  cx + c0 * radius, cy + s0 * radius, r, g, b, 0.0f,
                  cx + c1 * radius, cy + s1 * radius, r, g, b, 0.0f,
                  cx + c1 * r2, cy + s1 * r2, r, g, b, a2);
    // Crisp 0.9px outer optical rim
    BatchLine(cx + c0 * radius, cy + s0 * radius, cx + c1 * radius, cy + s1 * radius,
              0.9f, r, g, b, aRim);
  }
  // Tiny bright upper-left highlight dot at (-0.36r, -0.36r)
  BatchCircleGlow(cx - radius * 0.36f, cy - radius * 0.36f, std::max(2.0f, radius * 0.14f),
                  1.0f, 1.0f, 1.0f, alpha * 0.45f, 10);
}

void ShaderBackdrop::FlushBatch(bool additive) {
  if (batchVerts_.empty()) return;
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, additive ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
  glUseProgram(progBatch_);
  glUniform2f(uBatchScreen_, static_cast<float>(width_), static_cast<float>(height_));
  glBindVertexArray(batchVao_);
  glBindBuffer(GL_ARRAY_BUFFER, batchVbo_);
  size_t count = std::min(batchVerts_.size(), kMaxBatchVerts);
  glBufferSubData(GL_ARRAY_BUFFER, 0, count * sizeof(BatchVertex), batchVerts_.data());
  glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(count));
  glBindVertexArray(0);
  glDisable(GL_BLEND);
  batchVerts_.clear();
}

void ShaderBackdrop::DrawOverlayForStyle(BackdropStyle style, const PaletteTheme& theme,
                                         float timeSec, bool ecoMode, float alphaScale) {
  if (alphaScale <= 0.01f) return;
  float w = static_cast<float>(width_);
  float h = static_cast<float>(height_);
  float t = ecoMode ? timeSec * 0.15f : timeSec;
  auto C = [&](const ColorRGB& rgb, int role) -> const ColorRGB& {
    return (role == 0) ? rgb : ((role == 1) ? theme.secondary : theme.accent);
  };

  // -------------------------------------------------------------------------
  // 0: GRID (60 stars + shooting stars + exact 14-point Mountains + 2px horizon)
  // -------------------------------------------------------------------------
  if (style == BackdropStyle::Grid) {
    float horY = h * 0.78f; // bottom 22%

    // 60 stars matching SynthwaveBackdrop.tsx exact coordinates & sizes
    for (int i = 0; i < 60; ++i) {
      float sx = (static_cast<float>((i * 73) % 97) + 1.5f) * 0.01f * w;
      float sy = (static_cast<float>((i * 41) % 56) + 2.0f) * 0.01f * h;
      float dia = (i % 5 == 0) ? 2.5f : ((i % 2 == 0) ? 1.5f : 1.0f);
      float dur = 1.8f + static_cast<float>(i % 5) * 0.7f;
      float delay = std::fmod(static_cast<float>(i) * 0.3f, 3.0f);
      float tw = ecoMode ? 0.65f : (0.28f + 0.60f * (0.5f + 0.5f * std::sin(((t + delay) / dur) * 2.0f * kPi)));
      BatchCircleGlow(sx, sy, dia * 1.15f, 1.f, 1.f, 1.f, tw * alphaScale, 10);
    }

    // Shooting stars matching ShootingStarsCanvas
    if (!ecoMode) {
      for (int slot = 0; slot < 2; ++slot) {
        float period = 3.6f + slot * 1.4f;
        float ph = std::fmod(t + slot * 1.8f, period);
        if (ph < 1.35f) {
          float seed = std::floor((t + slot * 1.8f) / period) * 17.3f + slot * 9.1f;
          float life = ph / 1.35f;
          float sx0 = w * (0.35f + 0.62f * Frac01(seed * 0.618f));
          float sy0 = h * (0.04f + 0.36f * Frac01(seed * 0.382f));
          float vx = -(6.0f + 5.0f * Frac01(seed * 0.271f)) * 42.0f;
          float vy = (1.6f + 2.0f * Frac01(seed * 0.419f)) * 42.0f;
          float headX = sx0 + vx * ph;
          float headY = sy0 + vy * ph;
          float tailLen = 58.0f + 52.0f * Frac01(seed * 0.812f);
          float vMag = std::sqrt(vx * vx + vy * vy);
          float tailX = headX - (vx / vMag) * tailLen;
          float tailY = headY - (vy / vMag) * tailLen;
          float envAlpha = std::sin(life * kPi) * 0.92f * alphaScale;
          BatchQuadGrad(tailX - 0.8f, tailY - 0.8f, theme.primary.r, theme.primary.g, theme.primary.b, 0.0f,
                        tailX + 0.8f, tailY + 0.8f, theme.primary.r, theme.primary.g, theme.primary.b, 0.0f,
                        headX + 1.1f, headY + 1.1f, 1.0f, 1.0f, 1.0f, envAlpha,
                        headX - 1.1f, headY - 1.1f, 1.0f, 1.0f, 1.0f, envAlpha);
          BatchCircleGlow(headX, headY, 3.6f, 1.0f, 1.0f, 1.0f, envAlpha, 10);
        }
      }
    }
    FlushBatch(true);

    // Exact 14-point Synthwave Mountains sitting at bottom:22% (horY = 561.6, height = 64px)
    static const float kMtnX[13] = {0, 120, 240, 390, 510, 620, 720, 850, 990, 1120, 1280, 1440, 1440};
    static const float kMtnY[13] = {90, 40, 78, 15, 65, 42, 88, 25, 72, 10, 68, 35, 120};
    for (int i = 0; i < 11; ++i) {
      float x0 = (kMtnX[i] / 1440.0f) * w;
      float x1 = (kMtnX[i + 1] / 1440.0f) * w;
      float y0 = horY - ((120.0f - kMtnY[i]) / 120.0f) * 64.0f;
      float y1 = horY - ((120.0f - kMtnY[i + 1]) / 120.0f) * 64.0f;
      BatchQuadGrad(x0, y0, 0.020f, 0.039f, 0.141f, 0.95f * alphaScale,
                    x1, y1, 0.020f, 0.039f, 0.141f, 0.95f * alphaScale,
                    x1, horY, 0.020f, 0.039f, 0.141f, 0.98f * alphaScale,
                    x0, horY, 0.020f, 0.039f, 0.141f, 0.98f * alphaScale);
    }
    FlushBatch(false);

    // Crisp glowing mountain ridge outline (primary 60% 1.5px)
    for (int i = 0; i < 11; ++i) {
      float x0 = (kMtnX[i] / 1440.0f) * w;
      float x1 = (kMtnX[i + 1] / 1440.0f) * w;
      float y0 = horY - ((120.0f - kMtnY[i]) / 120.0f) * 64.0f;
      float y1 = horY - ((120.0f - kMtnY[i + 1]) / 120.0f) * 64.0f;
      BatchLineGlow(x0, y0, x1, y1, 1.3f, 2.2f, theme.primary.r, theme.primary.g, theme.primary.b, 0.60f * alphaScale);
    }

    // 2px Horizon line (transparent -> accent@20% -> primary@50% -> accent@80% -> transparent) + soft glow
    float hx[5] = {0.0f, w * 0.20f, w * 0.50f, w * 0.80f, w};
    ColorRGB hc[5] = {theme.accent, theme.accent, theme.primary, theme.accent, theme.accent};
    float ha[5] = {0.0f, 0.53f, 0.95f, 0.53f, 0.0f};
    for (int i = 0; i < 4; ++i) {
      BatchQuadGrad(hx[i], horY - 1.2f, hc[i].r, hc[i].g, hc[i].b, ha[i] * alphaScale,
                    hx[i + 1], horY - 1.2f, hc[i + 1].r, hc[i + 1].g, hc[i + 1].b, ha[i + 1] * alphaScale,
                    hx[i + 1], horY + 1.2f, hc[i + 1].r, hc[i + 1].g, hc[i + 1].b, ha[i + 1] * alphaScale,
                    hx[i], horY + 1.2f, hc[i].r, hc[i].g, hc[i].b, ha[i] * alphaScale);
      BatchQuadGrad(hx[i], horY - 7.0f, hc[i].r, hc[i].g, hc[i].b, 0.0f,
                    hx[i + 1], horY - 7.0f, hc[i + 1].r, hc[i + 1].g, hc[i + 1].b, 0.0f,
                    hx[i + 1], horY, hc[i + 1].r, hc[i + 1].g, hc[i + 1].b, ha[i + 1] * 0.35f * alphaScale,
                    hx[i], horY, hc[i].r, hc[i].g, hc[i].b, ha[i] * 0.35f * alphaScale);
    }
    FlushBatch(true);
    return;
  }

  // -------------------------------------------------------------------------
  // 1: WARP (Exact 160 radial stars matching WarpStarsCanvas)
  // -------------------------------------------------------------------------
  if (style == BackdropStyle::Warp) {
    float cx = w * 0.5f, cy = h * 0.5f;
    float speed = ecoMode ? 0.65f : 6.5f;
    for (int i = 0; i < 160; ++i) {
      float sx = (Frac01(i * 0.75487766f) - 0.5f) * w * 1.1f;
      float sy = (Frac01(i * 0.56984029f) - 0.5f) * h * 1.1f;
      float z0 = Frac01(i * 0.417319f) * w;
      float z = w - std::fmod(t * speed * 60.0f + (w - z0), w);
      z = std::max(1.0f, z);
      float pz = std::min(w, z + speed * 2.4f);

      float k = 420.0f / z;
      float x = cx + sx * k;
      float y = cy + sy * k;
      float pk = 420.0f / pz;
      float px = cx + sx * pk;
      float py = cy + sy * pk;

      if (x < -80.f || x > w + 80.f || y < -80.f || y > h + 80.f) continue;

      float depth = 1.0f - z / w;
      float lw = std::max(0.7f, depth * 2.6f);
      float alpha = std::min(0.92f, depth * 1.2f) * alphaScale;
      ColorRGB c = (i % 7 == 0) ? theme.accent : ((i % 5 == 0) ? theme.primary : ColorRGB{0.878f, 0.906f, 1.0f});

      BatchLineGlow(px, py, x, y, lw, lw * 1.3f, c.r, c.g, c.b, alpha);
      if (z < w * 0.5f) {
        BatchCircleGlow(x, y, lw * 1.3f, 1.f, 1.f, 1.f, alpha * 0.85f, 8);
      }
    }
    FlushBatch(true);
    return;
  }

  // -------------------------------------------------------------------------
  // 2: WAVE (Exact NeonWaveCanvas: LOW yFactor = 0.68, 0.72, 0.76, 0.80 & env=sin(nx*PI))
  // -------------------------------------------------------------------------
  if (style == BackdropStyle::Wave) {
    struct WaveSpec { float amp, freq, speed, yFactor, alpha; int role; };
    const WaveSpec specs[4] = {
        {26.f, 0.0045f,  1.05f, 0.68f, 0.65f, 0},
        {20.f, 0.0068f, -1.45f, 0.72f, 0.55f, 2},
        {30.f, 0.0033f,  0.72f, 0.76f, 0.45f, 1},
        {16.f, 0.0086f, -1.15f, 0.80f, 0.35f, 0},
    };
    const int segs = 80;
    float dx = w / static_cast<float>(segs);

    // Subtle 0.055 fill under each wave
    for (int idx = 0; idx < 4; ++idx) {
      const auto& s = specs[idx];
      ColorRGB wc = C(theme.primary, s.role);
      for (int i = 0; i < segs; ++i) {
        float x0 = i * dx, x1 = (i + 1) * dx;
        float env0 = std::sin((x0 / w) * kPi);
        float env1 = std::sin((x1 / w) * kPi);
        float off0 = std::sin(x0 * s.freq + t * s.speed + idx * 1.4f) * s.amp + std::cos(x0 * s.freq * 0.52f - t * 0.75f) * (s.amp * 0.38f);
        float off1 = std::sin(x1 * s.freq + t * s.speed + idx * 1.4f) * s.amp + std::cos(x1 * s.freq * 0.52f - t * 0.75f) * (s.amp * 0.38f);
        float y0 = h * s.yFactor + off0 * env0;
        float y1 = h * s.yFactor + off1 * env1;
        BatchQuadGrad(x0, y0, wc.r, wc.g, wc.b, 0.06f * alphaScale,
                      x1, y1, wc.r, wc.g, wc.b, 0.06f * alphaScale,
                      x1, h, wc.r, wc.g, wc.b, 0.0f,
                      x0, h, wc.r, wc.g, wc.b, 0.0f);
      }
    }
    FlushBatch(false);

    // Smooth glowing feathered wave curves
    for (int idx = 0; idx < 4; ++idx) {
      const auto& s = specs[idx];
      ColorRGB wc = C(theme.primary, s.role);
      for (int i = 0; i < segs; ++i) {
        float x0 = i * dx, x1 = (i + 1) * dx;
        float env0 = std::sin((x0 / w) * kPi);
        float env1 = std::sin((x1 / w) * kPi);
        float off0 = std::sin(x0 * s.freq + t * s.speed + idx * 1.4f) * s.amp + std::cos(x0 * s.freq * 0.52f - t * 0.75f) * (s.amp * 0.38f);
        float off1 = std::sin(x1 * s.freq + t * s.speed + idx * 1.4f) * s.amp + std::cos(x1 * s.freq * 0.52f - t * 0.75f) * (s.amp * 0.38f);
        float y0 = h * s.yFactor + off0 * env0;
        float y1 = h * s.yFactor + off1 * env1;
        BatchLineGlow(x0, y0, x1, y1, 2.2f, 9.0f, wc.r, wc.g, wc.b, s.alpha * alphaScale);
      }
    }
    FlushBatch(true);
    return;
  }

  // -------------------------------------------------------------------------
  // 3: RAIN (Exact CyberCitySkyline 25 buildings + 34 vertical 1.5px rain drops!)
  // -------------------------------------------------------------------------
  if (style == BackdropStyle::Rain) {
    // Upper subtle stars
    for (int i = 0; i < 40; ++i) {
      float sx = (static_cast<float>((i * 73) % 97) + 1.5f) * 0.01f * w;
      float sy = (static_cast<float>((i * 41) % 52) + 2.0f) * 0.01f * h;
      float tw = ecoMode ? 0.5f : (0.25f + 0.55f * (0.5f + 0.5f * std::sin(t * 1.4f + i)));
      BatchCircleGlow(sx, sy, (i % 4 == 0) ? 1.8f : 1.1f, 1.f, 1.f, 1.f, tw * alphaScale, 8);
    }
    FlushBatch(true);

    // Exact 25 CyberCitySkyline buildings matching SynthwaveBackdrop.tsx
    struct Bldg { float x, bw, bh; };
    static const Bldg kBldgs[25] = {
        {0, 48, 86}, {46, 40, 128}, {84, 56, 70}, {138, 44, 148}, {180, 50, 96},
        {228, 38, 62}, {264, 58, 134}, {320, 44, 88}, {362, 48, 166}, {408, 46, 108},
        {452, 54, 72}, {504, 42, 142}, {544, 56, 84}, {598, 44, 120}, {640, 50, 74},
        {688, 46, 152}, {732, 42, 92}, {772, 58, 136}, {828, 44, 68}, {870, 50, 162},
        {918, 46, 102}, {962, 56, 124}, {1016, 44, 78}, {1058, 52, 138}, {1108, 62, 94},
    };
    float yGround = h * 0.84f; // bottom 16%
    float skyH = h * 0.25f;    // height 25% mapped to viewBox 220

    // Building bodies (#091138 96% + thin border stroke)
    for (int i = 0; i < 25; ++i) {
      float x = (kBldgs[i].x / 1200.0f) * w;
      float bw = (kBldgs[i].bw / 1200.0f) * w;
      float bh = (kBldgs[i].bh / 220.0f) * skyH;
      float topY = yGround - bh;
      BatchRect(x, topY, bw, bh, 0.035f, 0.067f, 0.220f, 0.96f * alphaScale);
      // Thin rgba(129,140,248,0.22) outline along left/top/right
      BatchLine(x, topY, x + bw, topY, 1.0f, 0.506f, 0.549f, 0.973f, 0.22f * alphaScale);
      BatchLine(x, topY, x, yGround, 1.0f, 0.506f, 0.549f, 0.973f, 0.22f * alphaScale);
      BatchLine(x + bw, topY, x + bw, yGround, 1.0f, 0.506f, 0.549f, 0.973f, 0.22f * alphaScale);
    }
    FlushBatch(false);

    // Lit skyscraper windows (#fde68a gold / #bae6fd cyan, 5x7 scaled)
    for (int i = 0; i < 25; ++i) {
      float x = (kBldgs[i].x / 1200.0f) * w;
      int cols = std::max(1, static_cast<int>(std::floor((kBldgs[i].bw - 10.0f) / 9.0f)));
      int rows = std::max(1, static_cast<int>(std::floor((kBldgs[i].bh - 18.0f) / 11.0f)));
      float bh = (kBldgs[i].bh / 220.0f) * skyH;
      float topY = yGround - bh;
      for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
          float seed = std::sin(static_cast<float>(i * 31 + r * 17 + c * 13) * 1.13f);
          if (seed <= 0.12f) continue;
          float wx = x + ((5.0f + c * 9.0f) / 1200.0f) * w;
          float wy = topY + ((8.0f + r * 11.0f) / 220.0f) * skyH;
          float ww = (5.0f / 1200.0f) * w;
          float wh = (7.0f / 220.0f) * skyH;
          bool warm = ((i + r + c) % 3 == 0);
          float wAlpha = ((0.18f + ((r * c) % 5) * 0.08f)) * alphaScale;
          if (warm) BatchRect(wx, wy, ww, wh, 0.992f, 0.902f, 0.541f, wAlpha);
          else      BatchRect(wx, wy, ww, wh, 0.729f, 0.902f, 0.992f, wAlpha);
        }
      }
    }
    // Base skyline glow bar (yGround - 12 .. yGround + 14)
    BatchRectVGrad(0.f, yGround - 20.f, w, 20.f,
                   theme.primary.r, theme.primary.g, theme.primary.b, 0.0f,
                   theme.primary.r, theme.primary.g, theme.primary.b, 0.34f * alphaScale);

    // EXACT 34 vertical rain drops matching SynthwaveBackdrop.tsx!
    // width: 1.5px, height: 22 + (i % 5) * 14, vertical gradient transparent -> primary/accent, fall -10vh -> 96vh
    for (int i = 0; i < 34; ++i) {
      float xPos = (static_cast<float>((i * 17 + 5) % 96) * 0.01f) * w;
      float dropH = 22.0f + static_cast<float>(i % 5) * 14.0f; // 22..78px
      float dur = (1.8f + static_cast<float>(i % 6) * 0.4f) * (ecoMode ? 2.8f : 1.0f);
      float delay = std::fmod(static_cast<float>(i) * 0.37f, 3.2f);
      float prog = Frac01((t + delay) / dur);
      float yTop = (-0.10f + prog * 1.06f) * h; // -10vh to 96vh
      ColorRGB rc = (i % 2 == 0) ? theme.primary : theme.accent;
      BatchRectVGrad(xPos, yTop, 1.5f, dropH,
                     rc.r, rc.g, rc.b, 0.0f,
                     rc.r, rc.g, rc.b, 0.78f * alphaScale);
      // Tiny luminous tip at bottom of drop
      BatchCircleGlow(xPos + 0.75f, yTop + dropH, 2.2f, rc.r, rc.g, rc.b, 0.55f * alphaScale, 8);
    }
    FlushBatch(true);
    return;
  }

  // -------------------------------------------------------------------------
  // 4: AURORA (18 sharpRays w/ #e0f2fe core + exact 12-vertex arctic ridge + 1px horizon)
  // -------------------------------------------------------------------------
  if (style == BackdropStyle::Aurora) {
    float ridgeY = h * 0.84f;
    for (int i = 0; i < 42; ++i) {
      float sx = (static_cast<float>((i * 73) % 97) + 1.5f) * 0.01f * w;
      float sy = (static_cast<float>((i * 41) % 52) + 2.0f) * 0.01f * h;
      BatchCircleGlow(sx, sy, 1.5f, 1.f, 1.f, 1.f, 0.44f * alphaScale, 8);
    }
    // 18 sharp vertical light pillars matching AuroraCanvas
    for (int i = 0; i < 18; ++i) {
      float rx = ((static_cast<float>(i) / 18.0f) * w) + std::sin(t * 0.35f + i) * 32.0f;
      float rH = h * (0.16f + static_cast<float>(i % 4) * 0.055f);
      float yMid = h * 0.42f + std::sin(rx * 0.003f + t * 0.35f) * 42.0f;
      float pulse = ecoMode ? 0.55f : (0.30f + 0.70f * (0.5f + 0.5f * std::sin(t * 1.1f + i * 1.3f)));
      ColorRGB rc = (i % 2 == 0) ? theme.primary : theme.accent;
      float rw = 5.5f;
      BatchQuadGrad(rx - rw, yMid - rH, rc.r, rc.g, rc.b, 0.0f,
                    rx + rw, yMid - rH, rc.r, rc.g, rc.b, 0.0f,
                    rx + rw, yMid - rH * 0.25f, 0.878f, 0.949f, 0.996f, 0.26f * pulse * alphaScale,
                    rx - rw, yMid - rH * 0.25f, 0.878f, 0.949f, 0.996f, 0.26f * pulse * alphaScale);
      BatchQuadGrad(rx - rw, yMid - rH * 0.25f, 0.878f, 0.949f, 0.996f, 0.26f * pulse * alphaScale,
                    rx + rw, yMid - rH * 0.25f, 0.878f, 0.949f, 0.996f, 0.26f * pulse * alphaScale,
                    rx + rw, yMid + rH * 0.20f, rc.r, rc.g, rc.b, 0.46f * pulse * alphaScale,
                    rx - rw, yMid + rH * 0.20f, rc.r, rc.g, rc.b, 0.46f * pulse * alphaScale);
      BatchQuadGrad(rx - rw, yMid + rH * 0.20f, rc.r, rc.g, rc.b, 0.46f * pulse * alphaScale,
                    rx + rw, yMid + rH * 0.20f, rc.r, rc.g, rc.b, 0.46f * pulse * alphaScale,
                    rx + rw, yMid + rH * 0.55f, rc.r, rc.g, rc.b, 0.0f,
                    rx - rw, yMid + rH * 0.55f, rc.r, rc.g, rc.b, 0.0f);
    }
    FlushBatch(true);

    // Exact 12-vertex Arctic mountain silhouette SVG path at bottom 16% (h=11%)
    static const float kAurX[13] = {0, 110, 230, 380, 520, 640, 760, 910, 1060, 1210, 1340, 1440, 1440};
    static const float kAurY[13] = {68, 32, 62, 18, 58, 35, 72, 22, 64, 14, 52, 40, 100};
    float ridgeH = h * 0.11f;
    for (int i = 0; i < 11; ++i) {
      float x0 = (kAurX[i] / 1440.0f) * w, x1 = (kAurX[i + 1] / 1440.0f) * w;
      float y0 = ridgeY - ((100.0f - kAurY[i]) / 100.0f) * ridgeH;
      float y1 = ridgeY - ((100.0f - kAurY[i + 1]) / 100.0f) * ridgeH;
      BatchQuadGrad(x0, y0, 0.020f, 0.039f, 0.141f, 0.96f * alphaScale,
                    x1, y1, 0.020f, 0.039f, 0.141f, 0.96f * alphaScale,
                    x1, ridgeY, 0.020f, 0.039f, 0.141f, 0.98f * alphaScale,
                    x0, ridgeY, 0.020f, 0.039f, 0.141f, 0.98f * alphaScale);
    }
    FlushBatch(false);
    BatchLine(0.f, ridgeY, w, ridgeY, 1.2f, 0.576f, 0.773f, 0.992f, 0.25f * alphaScale);
    FlushBatch(true);
    return;
  }

  // -------------------------------------------------------------------------
  // 6: RIBBON (Exact SilkyRibbonCanvas: 24 primary diag + dots every 22px on s%3==1 + 18 cross diag)
  // -------------------------------------------------------------------------
  if (style == BackdropStyle::Ribbon) {
    ColorRGB rPalette[6] = {
        theme.primary,
        {56.f / 255.f, 214.f / 255.f, 1.0f},
        theme.accent,
        theme.secondary,
        {1.0f, 138.f / 255.f, 92.f / 255.f},
        {167.f / 255.f, 139.f / 255.f, 250.f / 255.f},
    };
    const int segs = 56;
    float dx = (w + 60.0f) / static_cast<float>(segs);

    // Band 1: 24 fluid diagonal strands bottom-left to top-right
    for (int s = 0; s < 24; ++s) {
      const ColorRGB& col = rPalette[s % 6];
      float alpha = (0.14f + static_cast<float>(s % 5) * 0.055f) * alphaScale;
      float lw = 0.85f + static_cast<float>(s % 3) * 0.4f;
      float spreadBase = (static_cast<float>(s) - 11.5f) * 3.8f;

      auto evalY = [&](float x) -> float {
        float nx = x / w;
        float baseDiag = h * (0.64f - nx * 0.24f);
        float arch = std::sin(nx * kPi * 1.15f - t * 0.42f) * h * 0.14f;
        float curl = std::cos(nx * 4.8f + t * 0.34f + static_cast<float>(s) * 0.19f) * h * 0.055f;
        float spread = spreadBase + std::sin(nx * 6.0f + t * 0.55f + static_cast<float>(s) * 0.25f) * 6.5f;
        return baseDiag + arch + curl + spread;
      };

      for (int i = 0; i < segs; ++i) {
        float x0 = -30.0f + i * dx;
        float x1 = x0 + dx;
        BatchLineGlow(x0, evalY(x0), x1, evalY(x1), lw, 2.2f, col.r, col.g, col.b, alpha);
      }

      if (s % 3 == 1) {
        for (float x = 20.0f; x < w; x += 22.0f) {
          float y = evalY(x);
          BatchCircleGlow(x, y, 2.8f, col.r, col.g, col.b, alpha * 1.8f, 8);
        }
      }
    }

    // Band 2: 18 crossing diagonal strands top-left to bottom-right
    for (int s = 0; s < 18; ++s) {
      const ColorRGB& col = rPalette[(s + 2) % 6];
      float alpha = (0.10f + static_cast<float>(s % 4) * 0.045f) * alphaScale;
      float lw = 0.7f + static_cast<float>(s % 3) * 0.3f;
      float spreadBase = (static_cast<float>(s) - 8.5f) * 3.4f;

      auto evalY = [&](float x) -> float {
        float nx = x / w;
        float baseDiag = h * (0.34f + nx * 0.34f);
        float arch = std::cos(nx * kPi * 1.1f + t * 0.38f) * h * 0.11f;
        float curl = std::sin(nx * 5.2f - t * 0.31f + static_cast<float>(s) * 0.22f) * h * 0.045f;
        float spread = spreadBase + std::cos(nx * 5.0f - t * 0.46f + static_cast<float>(s) * 0.2f) * 5.0f;
        return baseDiag + arch + curl + spread;
      };

      for (int i = 0; i < segs; ++i) {
        float x0 = -30.0f + i * dx;
        float x1 = x0 + dx;
        BatchLineGlow(x0, evalY(x0), x1, evalY(x1), lw, 1.8f, col.r, col.g, col.b, alpha);
      }
    }
    FlushBatch(true);
    return;
  }

  // -------------------------------------------------------------------------
  // 7: BUBBLES (Exact BubblesCanvas: 28 rimmed optical bokeh + 48 star sparkles)
  // -------------------------------------------------------------------------
  if (style == BackdropStyle::Bubbles) {
    for (int i = 0; i < 28; ++i) {
      float xBase = Frac01(i * 0.6180339f + 0.07f);
      float yBase = Frac01(i * 0.381966f + 0.11f);
      float r = 14.0f + static_cast<float>(i % 7) * 8.0f; // 14..62px
      float spd = (0.015f + static_cast<float>(i % 5) * 0.008f) * (ecoMode ? 0.2f : 1.0f);
      float bx = xBase * w + std::sin(t * 0.55f + i) * 28.0f;
      float by = Frac01(yBase - t * spd) * (h + 2.0f * r) - r;
      float alpha = (0.28f + 0.24f * (0.5f + 0.5f * std::sin(t * 1.1f + i * 1.7f))) * alphaScale;
      ColorRGB bc = C(theme.primary, i % 3);
      BatchBokehCircle(bx, by, r, bc.r, bc.g, bc.b, alpha, 28);
    }

    // 48 twinkling star sparkles
    for (int i = 0; i < 48; ++i) {
      float sx = Frac01(i * 0.754877f + 0.13f) * w;
      float sy = Frac01(i * 0.569840f + 0.05f) * h;
      float pulse = ecoMode ? 0.5f : (0.5f + 0.5f * std::sin(t * (1.2f + (i % 5) * 0.4f) + i * 2.1f));
      float sz = 1.6f + pulse * 1.8f;
      float al = (0.20f + 0.62f * pulse) * alphaScale;
      BatchLine(sx - sz, sy, sx + sz, sy, 0.9f, 1.f, 1.f, 1.f, al);
      BatchLine(sx, sy - sz, sx, sy + sz, 0.9f, 1.f, 1.f, 1.f, al);
    }
    FlushBatch(true);
    return;
  }

  // -------------------------------------------------------------------------
  // 9: HIGHWAY (Exact HighwayCanvas: horizon 0.54h, 10-pt mountains, opaque lamps & 4 tree types BEFORE glows!)
  // -------------------------------------------------------------------------
  if (style == BackdropStyle::Highway) {
    float horY = h * 0.54f;
    float cx = w * 0.5f;
    float zHorizon = 24.0f;
    float scrollSpeed = t * 7.2f;
    float roadHalfBot = w * 0.36f;
    float roadHalfTop = 2.0f / zHorizon * roadHalfBot;

    // 1. Opaque Mountain Silhouette (#050922 96%) — exact 10-point polygon from HighwayCanvas
    static const float kHwX[10] = {0.f, 0.08f, 0.18f, 0.30f, 0.42f, 0.58f, 0.72f, 0.85f, 0.94f, 1.0f};
    static const float kHwY[10] = {0.54f, 0.47f, 0.50f, 0.43f, 0.51f, 0.49f, 0.42f, 0.48f, 0.45f, 0.54f};
    for (int i = 0; i < 9; ++i) {
      float x0 = kHwX[i] * w, x1 = kHwX[i + 1] * w;
      float y0 = kHwY[i] * h, y1 = kHwY[i + 1] * h;
      BatchTri(x0, y0, x1, y1, x1, horY, 0.020f, 0.035f, 0.133f, 0.96f * alphaScale);
      BatchTri(x0, y0, x1, horY, x0, horY, 0.020f, 0.035f, 0.133f, 0.96f * alphaScale);
    }

    // 2. Opaque Asphalt Road (#040717) + Road Center Sheen
    BatchTri(cx - roadHalfTop, horY, cx + roadHalfTop, horY, cx + roadHalfBot, h,
             0.016f, 0.027f, 0.090f, 0.98f * alphaScale);
    BatchTri(cx - roadHalfTop, horY, cx + roadHalfBot, h, cx - roadHalfBot, h,
             0.016f, 0.027f, 0.090f, 0.98f * alphaScale);

    // 3. Opaque Roadside Tree Bodies & Slanted Streetlamp Poles (back-to-front: z = 23 down to 1.0)
    float zBase = std::floor(scrollSpeed);
    float zFrac = scrollSpeed - zBase;
    for (int step = 22; step >= 0; --step) {
      float z = static_cast<float>(step) + (1.0f - zFrac);
      if (z < 1.05f || z >= zHorizon) continue;
      int worldZ = static_cast<int>(zBase) + (23 - step);
      float p = 1.0f / z;
      float y = horY + (h - horY) * p;
      float edgeHalf = roadHalfBot * p;

      // Trees at worldZ % 11 == 2 || 7 (both sides)
      if (worldZ % 11 == 2 || worldZ % 11 == 7) {
        int variant = (worldZ + (worldZ % 11 == 7 ? 2 : 0)) % 4;
        for (int side = -1; side <= 1; side += 2) {
          float treeX = cx + side * (edgeHalf + (95.0f + (variant % 2) * 35.0f) * p);
          float th = (variant == 1 ? 155.f : (variant == 0 ? 140.f : 118.f)) * p;
          if (variant == 1) {
            // Cypress dark body
            BatchTri(treeX, y - th, treeX - 18.f * p, y - th * 0.12f, treeX + 18.f * p, y - th * 0.12f,
                     0.016f, 0.039f, 0.122f, 0.96f * alphaScale);
          } else if (variant == 2) {
            // Oak dark canopy polygon
            BatchRect(treeX - 5.f * p, y - th * 0.55f, 10.f * p, th * 0.55f, 0.02f, 0.03f, 0.10f, 0.96f * alphaScale);
            for (int k = 0; k < 10; ++k) {
              float a0 = (static_cast<float>(k) / 10.f) * 2.f * kPi;
              float a1 = (static_cast<float>(k + 1) / 10.f) * 2.f * kPi;
              BatchTri(treeX, y - th * 0.68f,
                       treeX + std::cos(a0) * 34.f * p, y - th * 0.68f + std::sin(a0) * 24.f * p,
                       treeX + std::cos(a1) * 34.f * p, y - th * 0.68f + std::sin(a1) * 24.f * p,
                       0.016f, 0.039f, 0.122f, 0.96f * alphaScale);
            }
          } else if (variant == 3) {
            // Umbrella flat-top acacia
            BatchRect(treeX - 4.f * p, y - th * 0.65f, 8.f * p, th * 0.65f, 0.02f, 0.03f, 0.10f, 0.96f * alphaScale);
            BatchTri(treeX - 48.f * p, y - th * 0.65f, treeX, y - th * 0.90f, treeX + 48.f * p, y - th * 0.65f,
                     0.016f, 0.039f, 0.122f, 0.96f * alphaScale);
          } else {
            // Palm trunk
            BatchLine(treeX, y, treeX + side * 8.f * p, y - th, std::max(1.2f, 7.f * p),
                      0.024f, 0.043f, 0.141f, 0.96f * alphaScale);
          }
        }
      }

      // Streetlamp dark poles at worldZ % 4 == 0
      if (worldZ % 4 == 0) {
        for (int side = -1; side <= 1; side += 2) {
          float poleBaseX = cx + side * (edgeHalf + 14.0f * p);
          float poleTopX = cx + side * (edgeHalf + 26.0f * p);
          float poleH = 148.0f * p;
          float poleTopY = y - poleH;
          float armX = poleTopX - side * 26.0f * p;
          float armY = poleTopY + 8.0f * p;
          BatchLine(poleBaseX, y, poleTopX, poleTopY, std::max(1.2f, 3.6f * p),
                    0.047f, 0.078f, 0.220f, 0.96f * alphaScale);
          BatchLine(poleTopX, poleTopY, armX, armY, std::max(1.0f, 2.8f * p),
                    0.047f, 0.078f, 0.220f, 0.96f * alphaScale);
        }
      }
    }
    FlushBatch(false);

    // 4. Additive Highway Glowing Features: Horizon, 1/z verge lines, shoulders, dashes, lamp bulbs + cones + tree neon rims!
    BatchLineGlow(0.f, horY, w, horY, 1.8f, 4.5f, theme.primary.r, theme.primary.g, theme.primary.b, 0.85f * alphaScale);
    for (int side = -1; side <= 1; side += 2) {
      BatchLineGlow(cx + side * roadHalfTop, horY, cx + side * roadHalfBot, h,
                    2.6f, 7.0f, theme.primary.r, theme.primary.g, theme.primary.b, 0.95f * alphaScale);
      BatchLine(cx + side * roadHalfTop * 0.82f, horY, cx + side * roadHalfBot * 0.82f, h,
                1.2f, 1.f, 1.f, 1.f, 0.26f * alphaScale);
    }

    for (int step = 22; step >= 0; --step) {
      float z = static_cast<float>(step) + (1.0f - zFrac);
      if (z < 1.05f || z >= zHorizon) continue;
      int worldZ = static_cast<int>(zBase) + (23 - step);
      float p = 1.0f / z;
      float y = horY + (h - horY) * p;
      float edgeHalf = roadHalfBot * p;

      // Verge transverse lines ONLY outside road shoulders
      float vergeAlpha = std::min(0.45f, 0.14f + 0.42f * p) * alphaScale;
      BatchLine(0.f, y, cx - edgeHalf, y, std::max(0.8f, 1.6f * p), theme.secondary.r, theme.secondary.g, theme.secondary.b, vergeAlpha);
      BatchLine(cx + edgeHalf, y, w, y, std::max(0.8f, 1.6f * p), theme.secondary.r, theme.secondary.g, theme.secondary.b, vergeAlpha);

      // Center dashes
      if (worldZ % 2 == 0) {
        float pNext = 1.0f / std::max(0.6f, z - 0.55f);
        float yNext = horY + (h - horY) * pNext;
        float dw = std::max(1.5f, 7.5f * p);
        BatchLineGlow(cx, y, cx, std::min(h, yNext), dw, dw * 1.4f,
                      theme.accent.r, theme.accent.g, theme.accent.b, 0.92f * alphaScale);
      }

      // Tree neon outlines/fronds
      if (worldZ % 11 == 2 || worldZ % 11 == 7) {
        int variant = (worldZ + (worldZ % 11 == 7 ? 2 : 0)) % 4;
        for (int side = -1; side <= 1; side += 2) {
          float treeX = cx + side * (edgeHalf + (95.0f + (variant % 2) * 35.0f) * p);
          float th = (variant == 1 ? 155.f : (variant == 0 ? 140.f : 118.f)) * p;
          ColorRGB tc = (variant % 2 == 0) ? theme.accent : theme.primary;
          float ta = std::min(0.88f, 0.25f + p * 0.85f) * alphaScale;
          if (variant == 0) {
            float crownX = treeX + side * 8.f * p, crownY = y - th;
            for (int f = 0; f < 6; ++f) {
              float ang = -kPi * 0.85f + static_cast<float>(f) * (kPi * 0.34f);
              BatchLineGlow(crownX, crownY,
                            crownX + std::cos(ang) * 38.f * p, crownY + std::sin(ang) * 26.f * p,
                            std::max(1.0f, 2.0f * p), 2.5f * p, tc.r, tc.g, tc.b, ta);
            }
          } else if (variant == 1) {
            BatchLineGlow(treeX, y - th, treeX - 18.f * p, y - th * 0.12f, std::max(1.0f, 1.5f * p), 2.f * p, tc.r, tc.g, tc.b, ta);
            BatchLineGlow(treeX, y - th, treeX + 18.f * p, y - th * 0.12f, std::max(1.0f, 1.5f * p), 2.f * p, tc.r, tc.g, tc.b, ta);
          } else if (variant == 2) {
            for (int k = 0; k < 10; ++k) {
              float a0 = (static_cast<float>(k) / 10.f) * 2.f * kPi;
              float a1 = (static_cast<float>(k + 1) / 10.f) * 2.f * kPi;
              BatchLine(treeX + std::cos(a0) * 34.f * p, y - th * 0.68f + std::sin(a0) * 24.f * p,
                        treeX + std::cos(a1) * 34.f * p, y - th * 0.68f + std::sin(a1) * 24.f * p,
                        std::max(1.0f, 1.6f * p), tc.r, tc.g, tc.b, ta * 0.85f);
            }
          } else {
            BatchLineGlow(treeX - 48.f * p, y - th * 0.65f, treeX, y - th * 0.90f, std::max(1.0f, 1.6f * p), 2.f * p, tc.r, tc.g, tc.b, ta);
            BatchLineGlow(treeX, y - th * 0.90f, treeX + 48.f * p, y - th * 0.65f, std::max(1.0f, 1.6f * p), 2.f * p, tc.r, tc.g, tc.b, ta);
          }
        }
      }

      // Streetlamp glowing bulbs + downward light cones
      if (worldZ % 4 == 0) {
        for (int side = -1; side <= 1; side += 2) {
          float poleTopX = cx + side * (edgeHalf + 26.0f * p);
          float poleTopY = y - 148.0f * p;
          float armX = poleTopX - side * 26.0f * p;
          float armY = poleTopY + 8.0f * p;
          BatchCircleGlow(armX, armY, 18.0f * p, theme.accent.r, theme.accent.g, theme.accent.b, 0.58f * alphaScale, 12);
          BatchCircleGlow(armX, armY, 5.0f * p, 1.f, 1.f, 1.f, 0.92f * alphaScale, 8);
          BatchTri(armX, armY, armX - 38.f * p, y, armX + 38.f * p, y,
                   theme.accent.r, theme.accent.g, theme.accent.b, 0.07f * alphaScale);
        }
      }
    }
    FlushBatch(true);
    return;
  }

  // -------------------------------------------------------------------------
  // 10: TUNNEL (Exact TunnelCanvas: STATIC 8-sided octagons, cy=0.48h, 0.72 vertical squash, 12 rings!)
  // -------------------------------------------------------------------------
  if (style == BackdropStyle::Tunnel) {
    float cx = w * 0.5f, cy = h * 0.48f;
    float maxR = std::max(w, h) * 0.72f;
    constexpr float kSquash = 0.72f;

    // 8 static radial perspective lines
    for (int v = 0; v < 8; ++v) {
      float a = (static_cast<float>(v) / 8.0f) * 2.0f * kPi + kPi / 8.0f;
      float x0 = cx + std::cos(a) * 18.f;
      float y0 = cy + std::sin(a) * 18.f * kSquash;
      float x1 = cx + std::cos(a) * maxR;
      float y1 = cy + std::sin(a) * maxR * kSquash;
      BatchLine(x0, y0, x1, y1, 1.3f, theme.secondary.r, theme.secondary.g, theme.secondary.b, 0.24f * alphaScale);
    }

    // 12 static-angle receding perspective-squashed octagons
    const int nRings = 12;
    for (int i = 0; i < nRings; ++i) {
      float p = Frac01(static_cast<float>(i) / static_cast<float>(nRings) + t * 0.28f);
      float z = std::pow(p, 2.35f);
      float r = 18.f + z * (maxR - 18.f);
      float alpha = std::min(1.0f, p * 2.2f) * (0.26f + 0.74f * z) * alphaScale;
      ColorRGB rc = C(theme.primary, i % 3);
      float lw = 1.0f + z * 2.4f;

      for (int v = 0; v < 8; ++v) {
        float a0 = (static_cast<float>(v) / 8.0f) * 2.0f * kPi + kPi / 8.0f;
        float a1 = (static_cast<float>(v + 1) / 8.0f) * 2.0f * kPi + kPi / 8.0f;
        float x0 = cx + std::cos(a0) * r, y0 = cy + std::sin(a0) * r * kSquash;
        float x1 = cx + std::cos(a1) * r, y1 = cy + std::sin(a1) * r * kSquash;
        BatchLineGlow(x0, y0, x1, y1, lw, lw * 2.2f, rc.r, rc.g, rc.b, alpha * 0.85f);
      }
    }
    FlushBatch(true);
    return;
  }

  // -------------------------------------------------------------------------
  // 11: FIREFLIES (Rolling woodland silhouette 0.88h + 48 warm fireflies)
  // -------------------------------------------------------------------------
  if (style == BackdropStyle::Fireflies) {
    const int segs = 40;
    float dx = w / static_cast<float>(segs);
    for (int i = 0; i < segs; ++i) {
      float x0 = i * dx, x1 = (i + 1) * dx;
      float y0 = h * 0.88f - std::sin(x0 * 0.007f) * 14.f - std::cos(x0 * 0.019f) * 8.f - std::sin(x0 * 0.043f) * 4.f;
      float y1 = h * 0.88f - std::sin(x1 * 0.007f) * 14.f - std::cos(x1 * 0.019f) * 8.f - std::sin(x1 * 0.043f) * 4.f;
      BatchQuadGrad(x0, y0, 0.016f, 0.039f, 0.129f, 0.96f * alphaScale,
                    x1, y1, 0.016f, 0.039f, 0.129f, 0.96f * alphaScale,
                    x1, h, 0.016f, 0.039f, 0.129f, 0.98f * alphaScale,
                    x0, h, 0.016f, 0.039f, 0.129f, 0.98f * alphaScale);
    }
    FlushBatch(false);

    for (int idx = 0; idx < 48; ++idx) {
      float bx = Frac01(idx * 0.6180339f + 0.13f) * 0.94f + 0.03f;
      float by = 0.20f + Frac01(idx * 0.381966f + 0.09f) * 0.74f;
      float cx = (bx + std::sin(t * (0.18f + (idx % 5) * 0.05f) + idx * 1.7f) * (0.018f + (idx % 4) * 0.009f)) * w;
      float cy = (by + std::cos(t * (0.15f + (idx % 4) * 0.05f) + idx * 2.3f) * (0.016f + (idx % 3) * 0.010f)) * h;
      float rawGlow = ecoMode ? 0.52f
                              : (0.12f + 0.88f * std::pow(0.5f + 0.5f * std::sin(t * (0.58f + (idx % 7) * 0.14f) + idx * 0.95f), 2.2f));
      bool inCenter = (std::abs(bx - 0.5f) < 0.25f && std::abs(by - 0.46f) < 0.19f);
      float zScale = (inCenter ? 0.5f : 1.0f) * alphaScale;
      float rad = 2.0f + static_cast<float>(idx % 4) * 0.85f;
      ColorRGB fc = (idx % 5 == 0) ? theme.accent : ((idx % 7 == 0) ? theme.primary
                        : ((idx % 2 == 0) ? ColorRGB{0.99f, 0.88f, 0.28f} : ColorRGB{0.75f, 0.95f, 0.39f}));

      float glowR = rad * (5.2f + rawGlow * 3.4f);
      BatchCircleGlow(cx, cy, glowR, fc.r, fc.g, fc.b, 0.46f * rawGlow * zScale, 18);
      BatchCircleGlow(cx, cy, rad * 1.25f, 0.99f, 0.98f, 0.76f, 0.72f * rawGlow * zScale, 12);
    }
    FlushBatch(true);
    return;
  }

  // -------------------------------------------------------------------------
  // 12: PRISM (Exact PrismCanvas: 6 volumetric beams w/ #e0f2fe core filament + 24 crystals w/ rim & spine)
  // -------------------------------------------------------------------------
  if (style == BackdropStyle::Prism) {
    for (int i = 0; i < 6; ++i) {
      float x1 = (0.08f + static_cast<float>(i) * 0.18f + 0.06f * std::sin(t * 0.38f + i)) * w;
      float x2 = x1 + (static_cast<float>(i % 2 == 0 ? 1 : -1)) * (160.f + std::cos(t * 0.28f + i) * 70.f);
      float bw = 95.f + static_cast<float>(i % 3) * 40.f;
      ColorRGB bc = C(theme.primary, i % 3);
      // Smooth transverse feather: left edge 0 -> center core -> right edge 0
      BatchQuadGrad(x1 - bw * 0.5f, 0.f, bc.r, bc.g, bc.b, 0.0f,
                    x1, 0.f, bc.r, bc.g, bc.b, 0.11f * alphaScale,
                    x2, h, bc.r, bc.g, bc.b, 0.04f * alphaScale,
                    x2 - bw * 0.7f, h, bc.r, bc.g, bc.b, 0.0f);
      BatchQuadGrad(x1, 0.f, bc.r, bc.g, bc.b, 0.11f * alphaScale,
                    x1 + bw * 0.5f, 0.f, bc.r, bc.g, bc.b, 0.0f,
                    x2 + bw * 0.7f, h, bc.r, bc.g, bc.b, 0.0f,
                    x2, h, bc.r, bc.g, bc.b, 0.04f * alphaScale);
      // Luminous #e0f2fe core filament down beam centerline
      BatchLineGlow(x1, 0.f, x2, h, 1.2f, 3.0f, 0.878f, 0.949f, 0.996f, 0.18f * alphaScale);
    }

    // 24 rotating crystals with interior gradient + 0.22 white rim + internal facet spine
    for (int i = 0; i < 24; ++i) {
      float fx = (Frac01(i * 0.6180339f + 0.08f) + std::sin(t * 0.24f + i) * 0.03f) * w;
      float fy = (Frac01(i * 0.381966f + 0.06f) + std::cos(t * 0.20f + i * 1.2f) * 0.03f) * h;
      int sides = (i % 3 == 0) ? 6 : ((i % 2 == 0) ? 4 : 3);
      float rad = 14.f + static_cast<float>(i % 5) * 8.5f;
      float rot = t * (0.20f + static_cast<float>(i % 4) * 0.08f) * (i % 2 == 0 ? 1.f : -1.f) + i;
      ColorRGB cc = C(theme.primary, i % 3);
      float alpha = (0.26f + 0.24f * std::sin(t * 0.9f + i)) * alphaScale;

      BatchCircleGlow(fx, fy, rad * 1.55f, cc.r, cc.g, cc.b, alpha * 0.28f, 14);
      for (int s = 0; s < sides; ++s) {
        float a0 = rot + (static_cast<float>(s) / sides) * 2.0f * kPi;
        float a1 = rot + (static_cast<float>(s + 1) / sides) * 2.0f * kPi;
        float x0 = fx + std::cos(a0) * rad, y0 = fy + std::sin(a0) * rad;
        float x1 = fx + std::cos(a1) * rad, y1 = fy + std::sin(a1) * rad;
        BatchTri(fx, fy, x0, y0, x1, y1, cc.r, cc.g, cc.b, alpha * 0.20f);
        BatchLine(x0, y0, x1, y1, 1.4f, 1.f, 1.f, 1.f, alpha * 0.65f);
        BatchLineGlow(x0, y0, x1, y1, 1.2f, 2.2f, cc.r, cc.g, cc.b, alpha * 0.95f);
      }
      // Internal crystal facet spine line
      float s0 = rot, s1 = rot + (static_cast<float>(sides / 2) / sides) * 2.0f * kPi;
      BatchLine(fx + std::cos(s0) * rad, fy + std::sin(s0) * rad, fx, fy, 1.0f, 1.f, 1.f, 1.f, alpha * 0.42f);
      BatchLine(fx, fy, fx + std::cos(s1) * rad, fy + std::sin(s1) * rad, 1.0f, 1.f, 1.f, 1.f, alpha * 0.42f);
    }
    FlushBatch(true);
    return;
  }
}

void ShaderBackdrop::Render(BackdropStyle currStyle, BackdropStyle prevStyle, float mixAlpha,
                            const PaletteTheme& theme, float timeSec, bool ecoMode, bool scanlines) {
  glBindVertexArray(vao_);

  // 1. Render base GPU shader pass into mainFbo_ (1280x720)
  glBindFramebuffer(GL_FRAMEBUFFER, mainFbo_);
  glViewport(0, 0, width_, height_);
  glUseProgram(progBackdrop_);
  glUniform2f(uResolution_, static_cast<float>(width_), static_cast<float>(height_));
  glUniform1f(uTime_, timeSec);
  glUniform1i(uStyleA_, static_cast<int>(currStyle));
  glUniform1i(uStyleB_, static_cast<int>(prevStyle));
  glUniform1f(uMix_, mixAlpha);
  glUniform1f(uEco_, ecoMode ? 1.0f : 0.0f);
  glUniform1f(uScanlines_, scanlines ? 1.0f : 0.0f);
  glUniform3f(uPrimary_, theme.primary.r, theme.primary.g, theme.primary.b);
  glUniform3f(uSecondary_, theme.secondary.r, theme.secondary.g, theme.secondary.b);
  glUniform3f(uAccent_, theme.accent.r, theme.accent.g, theme.accent.b);
  glUniform3f(uSkyTop_, theme.skyTop.r, theme.skyTop.g, theme.skyTop.b);
  glUniform3f(uSkyMid_, theme.skyMid.r, theme.skyMid.g, theme.skyMid.b);
  glUniform3f(uSkyHorizon_, theme.skyHorizon.r, theme.skyHorizon.g, theme.skyHorizon.b);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, matrixAtlasTex_);
  glUniform1i(uMatrixAtlas_, 0);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

  // 1B. Draw crisp batched vector overlay layers onto mainFbo_ (feeds screen & frosted glass blur!)
  if (mixAlpha < 0.999f && prevStyle != currStyle) {
    DrawOverlayForStyle(prevStyle, theme, timeSec, ecoMode, 1.0f - mixAlpha);
  }
  DrawOverlayForStyle(currStyle, theme, timeSec, ecoMode, mixAlpha);

  // 2. Blit mainFbo_ to default screen FBO (0)
  glBindFramebuffer(GL_READ_FRAMEBUFFER, mainFbo_);
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
  glBlitFramebuffer(0, 0, width_, height_, 0, 0, width_, height_, GL_COLOR_BUFFER_BIT, GL_NEAREST);

  // 3. Multi-stage Silky Gaussian Blur Pyramid (ZERO 4x4 blockiness!)
  glBindVertexArray(vao_);
  int hw = width_ / 2;
  int hh = height_ / 2;
  int qw = width_ / 4;
  int qh = height_ / 4;

  glUseProgram(progBlur_);
  glActiveTexture(GL_TEXTURE0);
  glUniform1i(uBlurTex_, 0);

  // Stage A (Half-res 640x360): 2-pass ~2px subtle optical blur -> halfCrispTex_
  glViewport(0, 0, hw, hh);
  glBindFramebuffer(GL_FRAMEBUFFER, halfTempFbo_);
  glBindTexture(GL_TEXTURE_2D, mainTex_);
  glUniform2f(uBlurDir_, 1.05f / static_cast<float>(hw), 0.0f);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

  glBindFramebuffer(GL_FRAMEBUFFER, halfCrispFbo_);
  glBindTexture(GL_TEXTURE_2D, halfTempTex_);
  glUniform2f(uBlurDir_, 0.0f, 1.05f / static_cast<float>(hh));
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

  // Stage B (Quarter-res 320x180): 4-pass wide Gaussian cascade (step 1.25 then 2.35)
  glViewport(0, 0, qw, qh);
  glBindFramebuffer(GL_FRAMEBUFFER, blurFboA_);
  glBindTexture(GL_TEXTURE_2D, halfCrispTex_);
  glUniform2f(uBlurDir_, 1.25f / static_cast<float>(qw), 0.0f);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

  glBindFramebuffer(GL_FRAMEBUFFER, blurFboB_);
  glBindTexture(GL_TEXTURE_2D, blurTexA_);
  glUniform2f(uBlurDir_, 0.0f, 1.25f / static_cast<float>(qh));
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

  glBindFramebuffer(GL_FRAMEBUFFER, blurFboA_);
  glBindTexture(GL_TEXTURE_2D, blurTexB_);
  glUniform2f(uBlurDir_, 2.35f / static_cast<float>(qw), 0.0f);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

  glBindFramebuffer(GL_FRAMEBUFFER, blurFboB_);
  glBindTexture(GL_TEXTURE_2D, blurTexA_);
  glUniform2f(uBlurDir_, 0.0f, 2.35f / static_cast<float>(qh));
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

  // Stage C (Upsample back to Half-res 640x360 w/ 9-tap tent filter & CSS saturate(1.24) boost -> halfWideTex_)
  glViewport(0, 0, hw, hh);
  glUseProgram(progUpsample_);
  glUniform1i(uUpTex_, 0);
  glUniform2f(uUpTexel_, 1.0f / static_cast<float>(qw), 1.0f / static_cast<float>(qh));
  glBindFramebuffer(GL_FRAMEBUFFER, halfWideFbo_);
  glBindTexture(GL_TEXTURE_2D, blurTexB_);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

  // Restore full viewport & screen framebuffer
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glViewport(0, 0, width_, height_);
  glBindVertexArray(0);
}

} // namespace neon85
