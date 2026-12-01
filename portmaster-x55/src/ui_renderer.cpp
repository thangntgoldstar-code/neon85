#include "ui_renderer.hpp"

#include FT_MULTIPLE_MASTERS_H
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sys/stat.h>
#include <vector>

namespace neon85 {

namespace {

constexpr float kPi = 3.14159265359f;

const char* kRectVS = R"(#version 300 es
layout(location = 0) in vec2 aPos;
uniform vec4 uBounds; // x, y, w, h in screen px
uniform vec2 uScreen;
out vec2 vLocal;
out vec2 vUv;
out vec2 vScreenUv;
void main() {
  vec2 px = uBounds.xy + aPos * uBounds.zw;
  vLocal = aPos * uBounds.zw;
  vUv = aPos;
  vec2 ndc = (px / uScreen) * 2.0 - 1.0;
  ndc.y = -ndc.y;
  vScreenUv = vec2(px.x / uScreen.x, 1.0 - px.y / uScreen.y);
  gl_Position = vec4(ndc, 0.0, 1.0);
}
)";

const char* kRectFS = R"(#version 300 es
precision highp float;
in vec2 vLocal;
in vec2 vUv;
in vec2 vScreenUv;
uniform vec2 uSize;
uniform vec2 uPad;
uniform float uRadius;
uniform vec4 uFillA;
uniform vec4 uFillB;
uniform int uGradMode; // 0=solid, 1=vertical, 2=horizontal, 3=diag135
uniform vec4 uBorder;
uniform float uBorderW;
uniform int uFrostedLevel; // 0=none, 1=subtle ~2.5px, 2=wide ~9px
uniform float uBevel;
uniform float uGlowSigma;
uniform float uGlowOuterOnly;
uniform sampler2D uBlurTex;
uniform sampler2D uSubtleBlurTex;
out vec4 fragColor;

float sdRoundBox(vec2 p, vec2 b, float r) {
  vec2 q = abs(p) - b + r;
  return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

void main() {
  vec2 halfSize = uSize * 0.5;
  float r = min(uRadius, min(halfSize.x, halfSize.y));
  float d = sdRoundBox(vLocal - uPad - halfSize, halfSize, r);

  if (uGlowSigma > 0.05) {
    float od = max(0.0, d);
    float g = exp(-(od * od) / (2.0 * uGlowSigma * uGlowSigma));
    g *= (1.0 - smoothstep(uGlowSigma * 2.45, uGlowSigma * 3.05, od));
    if (uGlowOuterOnly > 0.5) {
      g *= smoothstep(-0.9, 0.4, d);
    }
    float outA = uFillA.a * g;
    if (outA <= 0.001) discard;
    fragColor = vec4(uFillA.rgb, outA);
    return;
  }

  float alpha = 1.0 - smoothstep(-0.55, 0.55, d);
  if (alpha <= 0.001) discard;

  vec2 innerUv = clamp((vLocal - uPad) / max(uSize, vec2(1.0)), 0.0, 1.0);
  float gt = 0.0;
  if (uGradMode == 1) gt = innerUv.y;
  else if (uGradMode == 2) gt = innerUv.x;
  else if (uGradMode == 3) gt = clamp((innerUv.x + innerUv.y) * 0.5, 0.0, 1.0);
  vec4 fill = mix(uFillA, uFillB, gt);

  vec4 base = fill;
  if (uFrostedLevel > 0) {
    vec3 blurBg = (uFrostedLevel == 1)
                      ? texture(uSubtleBlurTex, vScreenUv).rgb
                      : texture(uBlurTex, vScreenUv).rgb;
    base.rgb = mix(blurBg, fill.rgb, clamp(fill.a, 0.0, 0.92));
    base.a = 1.0;
  }

  // Crisp optical glass top-left specular bevel & 1px upper rim (zero milky wash)
  if (uBevel > 0.5) {
    float diag = innerUv.x * 0.60 + innerUv.y * 0.40;
    float sheen = (1.0 - smoothstep(0.0, 0.40, diag)) * 0.075;
    float topHairline = (1.0 - smoothstep(0.0, 1.35, vLocal.y - uPad.y)) * smoothstep(-2.0, -0.2, d) * 0.18;
    base.rgb += vec3(sheen + topHairline);
  }

  float borderMask = 0.0;
  if (uBorderW > 0.05 && uBorder.a > 0.001) {
    float aa = 0.45;
    borderMask = smoothstep(-uBorderW - aa, -uBorderW + aa, d) * uBorder.a;
  }
  vec3 col = mix(base.rgb, uBorder.rgb, borderMask);
  float finalA = max(base.a, borderMask) * alpha;
  fragColor = vec4(col, finalA);
}
)";

const char* kGlowFS = R"(#version 300 es
precision mediump float;
in vec2 vUv;
uniform vec4 uColor;
uniform float uPow;
out vec4 fragColor;
void main() {
  float dist = length(vUv * 2.0 - 1.0);
  if (dist >= 1.0) discard;
  float k = max(0.8, uPow) * 1.65;
  float falloff = exp(-dist * dist * k) * (1.0 - smoothstep(0.72, 1.0, dist));
  fragColor = vec4(uColor.rgb, uColor.a * falloff);
}
)";

const char* kLineFS = R"(#version 300 es
precision highp float;
in vec2 vLocal;
uniform vec2 uA;
uniform vec2 uB;
uniform float uRadius;
uniform float uGlowSigma;
uniform vec4 uColor;
out vec4 fragColor;

float sdSegment(vec2 p, vec2 a, vec2 b) {
  vec2 pa = p - a, ba = b - a;
  float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-6), 0.0, 1.0);
  return length(pa - ba * h);
}

void main() {
  float d = sdSegment(vLocal, uA, uB) - uRadius;
  float a = 0.0;
  if (uGlowSigma > 0.05) {
    float od = max(0.0, d);
    a = exp(-(od * od) / (2.0 * uGlowSigma * uGlowSigma));
    a *= (1.0 - smoothstep(uGlowSigma * 2.45, uGlowSigma * 3.05, od));
  } else {
    a = 1.0 - smoothstep(-0.75, 0.75, d);
  }
  if (a <= 0.001) discard;
  fragColor = vec4(uColor.rgb, uColor.a * a);
}
)";

const char* kArcFS = R"(#version 300 es
precision highp float;
in vec2 vLocal;
uniform vec2 uCenter;
uniform float uRadius;
uniform float uHalfThick;
uniform float uStartAng;
uniform float uSweepAng;
uniform int uRoundCaps;
uniform float uGlowSigma;
uniform vec4 uColor;
uniform int uGradMode; // 0=solid, 1=diagonal 3-stop
uniform vec4 uColorB;
uniform vec4 uColorC;
uniform float uSize;
out vec4 fragColor;

void main() {
  vec2 p = vLocal - uCenter;
  float r = length(p);
  float ang = atan(p.y, p.x);
  float rel = mod(ang - uStartAng + 6.28318530718 * 2.0, 6.28318530718);

  float dRing = abs(r - uRadius) - uHalfThick;
  float d = dRing;

  if (uSweepAng < 6.282) {
    if (rel > uSweepAng) {
      if (uRoundCaps > 0) {
        vec2 p0 = vec2(cos(uStartAng), sin(uStartAng)) * uRadius;
        vec2 p1 = vec2(cos(uStartAng + uSweepAng), sin(uStartAng + uSweepAng)) * uRadius;
        d = min(length(p - p0), length(p - p1)) - uHalfThick;
      } else {
        float distAfter = (rel - uSweepAng) * r;
        float distBefore = (6.28318530718 - rel) * r;
        float dAng = min(distAfter, distBefore);
        d = max(dRing, dAng);
      }
    }
  }

  float a = 0.0;
  if (uGlowSigma > 0.05) {
    float od = max(0.0, d);
    a = exp(-(od * od) / (2.0 * uGlowSigma * uGlowSigma));
    a *= (1.0 - smoothstep(uGlowSigma * 2.45, uGlowSigma * 3.05, od));
  } else {
    a = 1.0 - smoothstep(-0.75, 0.75, d);
  }
  if (a <= 0.001) discard;

  vec4 col = uColor;
  if (uGradMode == 1) {
    float gt = clamp((vLocal.x + vLocal.y) / max(1.0, uSize), 0.0, 1.0);
    col = (gt < 0.5) ? mix(uColor, uColorB, gt * 2.0) : mix(uColorB, uColorC, (gt - 0.5) * 2.0);
  }
  fragColor = vec4(col.rgb, col.a * a);
}
)";

const char* kPolyVS = R"(#version 300 es
layout(location = 0) in vec2 aPos;
uniform vec2 uScreen;
void main() {
  vec2 ndc = (aPos / uScreen) * 2.0 - 1.0;
  ndc.y = -ndc.y;
  gl_Position = vec4(ndc, 0.0, 1.0);
}
)";

const char* kPolyFS = R"(#version 300 es
precision mediump float;
uniform vec4 uColor;
out vec4 fragColor;
void main() {
  fragColor = uColor;
}
)";

const char* kPolySdfVS = R"(#version 300 es
layout(location = 0) in vec2 aPos;
uniform vec4 uBounds;
uniform vec2 uScreen;
out vec2 vScreenPx;
void main() {
  vec2 px = uBounds.xy + aPos * uBounds.zw;
  vScreenPx = px;
  vec2 ndc = (px / uScreen) * 2.0 - 1.0;
  ndc.y = -ndc.y;
  gl_Position = vec4(ndc, 0.0, 1.0);
}
)";

const char* kPolySdfFS = R"(#version 300 es
precision highp float;
in vec2 vScreenPx;
uniform vec2 uPts[6];
uniform int uPtCount;
uniform float uWinding;
uniform float uGlowSigma;
uniform float uMirrorOriginY;
uniform float uMirrorFadeH;
uniform vec4 uColor;
out vec4 fragColor;

void main() {
  if (uMirrorFadeH > 0.5 && vScreenPx.y < uMirrorOriginY - 0.5) discard;

  float d2 = 1e12;
  bool inside = true;
  for (int i = 0; i < 6; ++i) {
    if (i >= uPtCount) break;
    int j = (i + 1 >= uPtCount) ? 0 : (i + 1);
    vec2 a = uPts[i];
    vec2 b = uPts[j];
    vec2 e = b - a;
    vec2 w = vScreenPx - a;
    vec2 proj = w - e * clamp(dot(w, e) / max(dot(e, e), 1e-6), 0.0, 1.0);
    d2 = min(d2, dot(proj, proj));
    if (uWinding * (e.x * w.y - e.y * w.x) < 0.0) {
      inside = false;
    }
  }
  float sd = (inside ? -1.0 : 1.0) * sqrt(d2);

  float a = 0.0;
  if (uGlowSigma > 0.05) {
    float od = max(0.0, sd);
    a = exp(-(od * od) / (2.0 * uGlowSigma * uGlowSigma));
    a *= (1.0 - smoothstep(uGlowSigma * 2.45, uGlowSigma * 3.05, od));
  } else {
    a = 1.0 - smoothstep(-0.6, 0.6, sd);
  }
  if (a <= 0.001) discard;

  if (uMirrorFadeH > 0.5) {
    float clipM = smoothstep(uMirrorOriginY - 0.5, uMirrorOriginY + 2.0, vScreenPx.y);
    float t = clamp((vScreenPx.y - uMirrorOriginY) / uMirrorFadeH, 0.0, 1.0);
    a *= clipM * pow(1.0 - t, 1.65);
  }

  fragColor = vec4(uColor.rgb, uColor.a * a);
}
)";

const char* kTextVS = R"(#version 300 es
layout(location = 0) in vec4 aVertex; // pos.xy, uv.xy
uniform vec2 uScreen;
out vec2 vUv;
out vec2 vScreenPx;
void main() {
  vScreenPx = aVertex.xy;
  vec2 ndc = (aVertex.xy / uScreen) * 2.0 - 1.0;
  ndc.y = -ndc.y;
  vUv = aVertex.zw;
  gl_Position = vec4(ndc, 0.0, 1.0);
}
)";

const char* kTextFS = R"(#version 300 es
precision mediump float;
in vec2 vUv;
in vec2 vScreenPx;
uniform sampler2D uGlyph;
uniform vec4 uColorA;
uniform vec4 uColorB;
uniform vec4 uColor2;
uniform vec4 uColor3;
uniform vec4 uSweepStops; // 0.0, p1, p2, p3
uniform int uGradMode; // 0=solid, 1=vertical, 2=horizontal, 3=4-stop horizontal sweep
uniform vec4 uGradBounds; // minX, maxX, minY, maxY
uniform float uMirrorOriginY;
uniform float uMirrorFadeH; // >0 enables reflection vertical fade downward from uMirrorOriginY
out vec4 fragColor;
void main() {
  if (uMirrorFadeH > 0.5 && vScreenPx.y < uMirrorOriginY - 0.5) discard;

  float a = texture(uGlyph, vUv).r;
  if (a <= 0.002) discard;

  vec4 col = uColorA;
  if (uGradMode == 1) {
    float gt = clamp((vScreenPx.y - uGradBounds.z) / max(1.0, uGradBounds.w - uGradBounds.z), 0.0, 1.0);
    col = mix(uColorA, uColorB, gt);
  } else if (uGradMode == 2) {
    float gt = clamp((vScreenPx.x - uGradBounds.x) / max(1.0, uGradBounds.y - uGradBounds.x), 0.0, 1.0);
    col = mix(uColorA, uColorB, gt);
  } else if (uGradMode == 3) {
    float t = clamp((vScreenPx.x - uGradBounds.x) / max(1.0, uGradBounds.y - uGradBounds.x), 0.0, 1.0);
    if (t <= uSweepStops.y) {
      float f = (t - uSweepStops.x) / max(0.0001, uSweepStops.y - uSweepStops.x);
      col = mix(uColorA, uColorB, clamp(f, 0.0, 1.0));
    } else if (t <= uSweepStops.z) {
      float f = (t - uSweepStops.y) / max(0.0001, uSweepStops.z - uSweepStops.y);
      col = mix(uColorB, uColor2, clamp(f, 0.0, 1.0));
    } else if (t <= uSweepStops.w) {
      float f = (t - uSweepStops.z) / max(0.0001, uSweepStops.w - uSweepStops.z);
      col = mix(uColor2, uColor3, clamp(f, 0.0, 1.0));
    } else {
      col = uColor3;
    }
  }

  if (uMirrorFadeH > 0.5) {
    float clipM = smoothstep(uMirrorOriginY - 0.5, uMirrorOriginY + 2.5, vScreenPx.y);
    float t = clamp((vScreenPx.y - uMirrorOriginY) / uMirrorFadeH, 0.0, 1.0);
    float fade = pow(1.0 - t, 1.65);
    col.a *= clipM * fade;
  }

  fragColor = vec4(col.rgb, col.a * a);
}
)";

const char* kCrtVS = R"(#version 300 es
layout(location = 0) in vec2 aPos;
out vec2 vUv;
void main() {
  vUv = aPos;
  gl_Position = vec4(aPos * 2.0 - 1.0, 0.0, 1.0);
}
)";

const char* kCrtFS = R"(#version 300 es
precision mediump float;
in vec2 vUv;
uniform vec2 uResolution;
uniform float uTime;
out vec4 fragColor;

void main() {
  float py = vUv.y * uResolution.y;
  float px = vUv.x * uResolution.x;

  float lineWave = 0.5 - 0.5 * cos(py * 2.0943951);
  float scanAlpha = smoothstep(0.25, 0.92, lineWave) * 0.28;
  float grille = (0.5 + 0.5 * sin(px * 2.0943951)) * 0.035;

  vec2 d = (vUv - 0.5) * 1.42;
  float vig = smoothstep(0.55, 1.08, dot(d, d)) * 0.38;

  float sweepPos = fract(vUv.y + uTime * 0.06);
  float sweep = exp(-abs(sweepPos - 0.5) * 26.0) * 0.035;

  float darkAlpha = clamp(scanAlpha + grille + vig, 0.0, 0.60);
  vec3 tint = vec3(0.01, 0.02, 0.06) * (1.0 - sweep) + vec3(0.18, 0.28, 0.45) * sweep;
  fragColor = vec4(tint, darkAlpha);
}
)";

GLuint Compile(GLenum t, const char* src) {
  GLuint s = glCreateShader(t);
  glShaderSource(s, 1, &src, nullptr);
  glCompileShader(s);
  return s;
}

GLuint BuildProg(const char* vs, const char* fs) {
  GLuint v = Compile(GL_VERTEX_SHADER, vs);
  GLuint f = Compile(GL_FRAGMENT_SHADER, fs);
  GLuint p = glCreateProgram();
  glAttachShader(p, v);
  glAttachShader(p, f);
  glLinkProgram(p);
  glDeleteShader(v);
  glDeleteShader(f);
  return p;
}

bool FileExists(const std::string& p) {
  struct stat st {};
  return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

void ApplyVariableWeight(FT_Library lib, FT_Face face, float weight) {
  if (!lib || !face || !FT_HAS_MULTIPLE_MASTERS(face)) return;
  FT_MM_Var* mm = nullptr;
  if (FT_Get_MM_Var(face, &mm) != 0 || !mm) return;
  std::vector<FT_Fixed> coords(mm->num_axis);
  for (FT_UInt i = 0; i < mm->num_axis; ++i) {
    coords[i] = mm->axis[i].def;
    if (mm->axis[i].tag == FT_MAKE_TAG('w', 'g', 'h', 't')) {
      FT_Fixed target = static_cast<FT_Fixed>(weight * 65536.0f);
      coords[i] = std::clamp(target, mm->axis[i].minimum, mm->axis[i].maximum);
    }
  }
  FT_Set_Var_Design_Coordinates(face, static_cast<FT_UInt>(coords.size()), coords.data());
  FT_Done_MM_Var(lib, mm);
}

uint32_t NextUtf8(const std::string& s, size_t& i) {
  uint8_t c = static_cast<uint8_t>(s[i]);
  if (c < 0x80) {
    i += 1;
    return c;
  }
  if ((c >> 5) == 0x6 && i + 1 < s.size()) {
    uint32_t cp = ((c & 0x1F) << 6) | (static_cast<uint8_t>(s[i + 1]) & 0x3F);
    i += 2;
    return cp;
  }
  if ((c >> 4) == 0xE && i + 2 < s.size()) {
    uint32_t cp = ((c & 0x0F) << 12) | ((static_cast<uint8_t>(s[i + 1]) & 0x3F) << 6) |
                  (static_cast<uint8_t>(s[i + 2]) & 0x3F);
    i += 3;
    return cp;
  }
  if ((c >> 3) == 0x1E && i + 3 < s.size()) {
    uint32_t cp = ((c & 0x07) << 18) | ((static_cast<uint8_t>(s[i + 1]) & 0x3F) << 12) |
                  ((static_cast<uint8_t>(s[i + 2]) & 0x3F) << 6) |
                  (static_cast<uint8_t>(s[i + 3]) & 0x3F);
    i += 4;
    return cp;
  }
  i += 1;
  return '?';
}

} // namespace

UiRenderer::~UiRenderer() { Shutdown(); }

bool UiRenderer::Init(int screenW, int screenH, const std::string& fontSearchDir) {
  screenW_ = screenW;
  screenH_ = screenH;

  progRect_ = BuildProg(kRectVS, kRectFS);
  progGlow_ = BuildProg(kRectVS, kGlowFS);
  progLine_ = BuildProg(kRectVS, kLineFS);
  progArc_ = BuildProg(kRectVS, kArcFS);
  progPoly_ = BuildProg(kPolyVS, kPolyFS);
  progPolySdf_ = BuildProg(kPolySdfVS, kPolySdfFS);
  progText_ = BuildProg(kTextVS, kTextFS);
  progCrt_ = BuildProg(kCrtVS, kCrtFS);

  glGenVertexArrays(1, &vao_);
  glGenBuffers(1, &vbo_);
  glBindVertexArray(vao_);
  glBindBuffer(GL_ARRAY_BUFFER, vbo_);
  glBufferData(GL_ARRAY_BUFFER, sizeof(float) * 256, nullptr, GL_DYNAMIC_DRAW);
  glEnableVertexAttribArray(0);
  glBindVertexArray(0);

  if (FT_Init_FreeType(&ftLib_) != 0) {
    std::fprintf(stderr, "Failed to init FreeType\n");
    return false;
  }

  const std::string regularCandidates[] = {
      fontSearchDir + "/ChakraPetch-Regular.ttf",
      fontSearchDir + "/ChakraPetch-Medium.ttf",
      fontSearchDir + "/NotoSans-Regular.ttf",
      fontSearchDir + "/DejaVuSans.ttf",
      "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
      "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
      "/usr/share/fonts/TTF/DejaVuSans.ttf",
  };
  const std::string boldCandidates[] = {
      fontSearchDir + "/ChakraPetch-Bold.ttf",
      fontSearchDir + "/ChakraPetch-SemiBold.ttf",
      fontSearchDir + "/NotoSans-Bold.ttf",
      fontSearchDir + "/DejaVuSans-Bold.ttf",
      "/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf",
      "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
      "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
  };
  const std::string displayCandidates[] = {
      fontSearchDir + "/Orbitron-ExtraBold.ttf",
      fontSearchDir + "/Orbitron-Bold.ttf",
      fontSearchDir + "/Orbitron-Variable.ttf",
      fontSearchDir + "/Orbitron-SemiBold.ttf",
      fontSearchDir + "/Orbitron-Regular.ttf",
  };
  const std::string glassBoldCandidates[] = {
      fontSearchDir + "/PlusJakartaSans-Bold.ttf",
      fontSearchDir + "/PlusJakartaSans-Variable.ttf",
      fontSearchDir + "/PlusJakartaSans-SemiBold.ttf",
      fontSearchDir + "/PlusJakartaSans-Regular.ttf",
      fontSearchDir + "/NotoSans-Bold.ttf",
      fontSearchDir + "/DejaVuSans-Bold.ttf",
      "/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf",
      "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
  };
  const std::string glassSemiCandidates[] = {
      fontSearchDir + "/PlusJakartaSans-SemiBold.ttf",
      fontSearchDir + "/PlusJakartaSans-Variable.ttf",
      fontSearchDir + "/PlusJakartaSans-Medium.ttf",
      fontSearchDir + "/PlusJakartaSans-Bold.ttf",
      fontSearchDir + "/NotoSans-Bold.ttf",
      fontSearchDir + "/DejaVuSans-Bold.ttf",
      "/usr/share/fonts/truetype/noto/NotoSans-Bold.ttf",
      "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
  };
  const std::string glassRegularCandidates[] = {
      fontSearchDir + "/PlusJakartaSans-Regular.ttf",
      fontSearchDir + "/PlusJakartaSans-Variable.ttf",
      fontSearchDir + "/PlusJakartaSans-Light.ttf",
      fontSearchDir + "/NotoSans-Regular.ttf",
      fontSearchDir + "/DejaVuSans.ttf",
      "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
      "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
  };

  for (const auto& p : regularCandidates) {
    if (FileExists(p) && FT_New_Face(ftLib_, p.c_str(), 0, &faceRegular_) == 0) break;
  }
  for (const auto& p : boldCandidates) {
    if (FileExists(p) && FT_New_Face(ftLib_, p.c_str(), 0, &faceBold_) == 0) break;
  }
  for (const auto& p : displayCandidates) {
    if (FileExists(p) && FT_New_Face(ftLib_, p.c_str(), 0, &faceDisplay_) == 0) break;
  }
  for (const auto& p : glassBoldCandidates) {
    if (FileExists(p) && FT_New_Face(ftLib_, p.c_str(), 0, &faceGlass_) == 0) break;
  }
  for (const auto& p : glassSemiCandidates) {
    if (FileExists(p) && FT_New_Face(ftLib_, p.c_str(), 0, &faceGlassSemi_) == 0) break;
  }
  for (const auto& p : glassRegularCandidates) {
    if (FileExists(p) && FT_New_Face(ftLib_, p.c_str(), 0, &faceGlassRegular_) == 0) break;
  }

  ApplyVariableWeight(ftLib_, faceRegular_, 400.0f);
  ApplyVariableWeight(ftLib_, faceBold_, 700.0f);
  ApplyVariableWeight(ftLib_, faceDisplay_, 800.0f);
  ApplyVariableWeight(ftLib_, faceGlass_, 700.0f);
  ApplyVariableWeight(ftLib_, faceGlassSemi_, 600.0f);
  ApplyVariableWeight(ftLib_, faceGlassRegular_, 400.0f);

  if (!faceBold_) faceBold_ = faceRegular_;
  if (!faceRegular_) faceRegular_ = faceBold_;
  if (!faceDisplay_) faceDisplay_ = faceBold_;
  if (!faceGlass_) faceGlass_ = faceBold_;
  if (!faceGlassSemi_) faceGlassSemi_ = faceGlass_;
  if (!faceGlassRegular_) faceGlassRegular_ = faceRegular_;

  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  return faceRegular_ != nullptr;
}

void UiRenderer::Shutdown() {
  for (auto& kv : glyphCache_) {
    if (kv.second.tex) glDeleteTextures(1, &kv.second.tex);
    if (kv.second.glowTex) glDeleteTextures(1, &kv.second.glowTex);
  }
  glyphCache_.clear();

  std::vector<FT_Face> uniqueFaces;
  FT_Face allFaces[6] = {
      faceRegular_, faceBold_, faceDisplay_, faceGlass_, faceGlassSemi_, faceGlassRegular_
  };
  for (FT_Face f : allFaces) {
    if (!f) continue;
    if (std::find(uniqueFaces.begin(), uniqueFaces.end(), f) == uniqueFaces.end()) {
      uniqueFaces.push_back(f);
    }
  }
  for (FT_Face f : uniqueFaces) {
    FT_Done_Face(f);
  }
  faceRegular_ = faceBold_ = faceDisplay_ = faceGlass_ = faceGlassSemi_ = faceGlassRegular_ = nullptr;

  if (ftLib_) FT_Done_FreeType(ftLib_);
  ftLib_ = nullptr;

  if (progRect_) glDeleteProgram(progRect_);
  if (progGlow_) glDeleteProgram(progGlow_);
  if (progLine_) glDeleteProgram(progLine_);
  if (progArc_) glDeleteProgram(progArc_);
  if (progPoly_) glDeleteProgram(progPoly_);
  if (progPolySdf_) glDeleteProgram(progPolySdf_);
  if (progText_) glDeleteProgram(progText_);
  if (progCrt_) glDeleteProgram(progCrt_);
  if (vao_) glDeleteVertexArrays(1, &vao_);
  if (vbo_) glDeleteBuffers(1, &vbo_);
  progRect_ = progGlow_ = progLine_ = progArc_ = progPoly_ = progPolySdf_ = progText_ = progCrt_ = vao_ = vbo_ = 0;
}

void UiRenderer::BeginFrame(GLuint blurredWideTex, GLuint blurredSubtleTex) {
  blurTex_ = blurredWideTex;
  subtleBlurTex_ = blurredSubtleTex ? blurredSubtleTex : blurredWideTex;
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void UiRenderer::SetAdditive(bool enabled) {
  glBlendFunc(GL_SRC_ALPHA, enabled ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
}

void UiRenderer::DrawRoundedRectInternal(float x, float y, float w, float h, float radius,
                                         const ColorRGBA& fillA, const ColorRGBA& fillB,
                                         int gradMode, const ColorRGBA& border,
                                         float borderWidth, int frostedLevel, bool bevelSheen,
                                         float glowSigma) {
  if (w <= 0.0f || h <= 0.0f) return;
  static const float kUnitQuad[8] = {0.f, 0.f, 1.f, 0.f, 0.f, 1.f, 1.f, 1.f};
  float pad = (glowSigma > 0.05f) ? (std::ceil(glowSigma * 3.05f) + 2.0f) : 0.0f;
  float bx = x - pad;
  float by = y - pad;
  float bw = w + pad * 2.0f;
  float bh = h + pad * 2.0f;

  glUseProgram(progRect_);
  glUniform4f(glGetUniformLocation(progRect_, "uBounds"), bx, by, bw, bh);
  glUniform2f(glGetUniformLocation(progRect_, "uScreen"), static_cast<float>(screenW_), static_cast<float>(screenH_));
  glUniform2f(glGetUniformLocation(progRect_, "uSize"), w, h);
  glUniform2f(glGetUniformLocation(progRect_, "uPad"), pad, pad);
  glUniform1f(glGetUniformLocation(progRect_, "uRadius"), radius);
  glUniform4f(glGetUniformLocation(progRect_, "uFillA"), fillA.r, fillA.g, fillA.b, fillA.a);
  glUniform4f(glGetUniformLocation(progRect_, "uFillB"), fillB.r, fillB.g, fillB.b, fillB.a);
  glUniform1i(glGetUniformLocation(progRect_, "uGradMode"), gradMode);
  glUniform4f(glGetUniformLocation(progRect_, "uBorder"), border.r, border.g, border.b, border.a);
  glUniform1f(glGetUniformLocation(progRect_, "uBorderW"), borderWidth);

  int effectiveFrost = 0;
  if (frostedLevel == 1 && subtleBlurTex_) effectiveFrost = 1;
  else if (frostedLevel >= 2 && blurTex_) effectiveFrost = 2;
  glUniform1i(glGetUniformLocation(progRect_, "uFrostedLevel"), effectiveFrost);
  glUniform1f(glGetUniformLocation(progRect_, "uBevel"), bevelSheen ? 1.0f : 0.0f);
  glUniform1f(glGetUniformLocation(progRect_, "uGlowSigma"), glowSigma);
  glUniform1f(glGetUniformLocation(progRect_, "uGlowOuterOnly"), 1.0f);

  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, blurTex_);
  glUniform1i(glGetUniformLocation(progRect_, "uBlurTex"), 0);
  glActiveTexture(GL_TEXTURE1);
  glBindTexture(GL_TEXTURE_2D, subtleBlurTex_);
  glUniform1i(glGetUniformLocation(progRect_, "uSubtleBlurTex"), 1);
  glActiveTexture(GL_TEXTURE0);

  glBindVertexArray(vao_);
  glBindBuffer(GL_ARRAY_BUFFER, vbo_);
  glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(kUnitQuad), kUnitQuad);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  glBindVertexArray(0);
}

void UiRenderer::DrawRoundedRect(float x, float y, float w, float h, float radius,
                                 const ColorRGBA& fill, const ColorRGBA& border,
                                 float borderWidth, bool frostedGlass, bool bevelSheen) {
  DrawRoundedRectInternal(x, y, w, h, radius, fill, fill, 0, border, borderWidth,
                          frostedGlass ? 2 : 0, bevelSheen, 0.0f);
}

void UiRenderer::DrawRoundedRectGradient(float x, float y, float w, float h, float radius,
                                         const ColorRGBA& fillA, const ColorRGBA& fillB,
                                         bool verticalGrad, const ColorRGBA& border,
                                         float borderWidth, bool frostedGlass, bool bevelSheen) {
  int gradMode = (fillA.r == fillB.r && fillA.g == fillB.g && fillA.b == fillB.b && fillA.a == fillB.a)
                     ? 0
                     : (verticalGrad ? 1 : 3);
  DrawRoundedRectInternal(x, y, w, h, radius, fillA, fillB, gradMode, border, borderWidth,
                          frostedGlass ? 2 : 0, bevelSheen, 0.0f);
}

void UiRenderer::DrawGlassRect(float x, float y, float w, float h, float radius,
                               const ColorRGBA& fill, const ColorRGBA& border,
                               float borderWidth, int frostedLevel, bool bevelSheen) {
  DrawRoundedRectInternal(x, y, w, h, radius, fill, fill, 0, border, borderWidth,
                          frostedLevel, bevelSheen, 0.0f);
}

void UiRenderer::DrawRoundedRectGlow(float x, float y, float w, float h, float radius,
                                     const ColorRGBA& color, float glowSigma, bool additive) {
  if (w <= 0.0f || h <= 0.0f || glowSigma <= 0.05f || color.a <= 0.001f) return;
  if (additive) glBlendFunc(GL_SRC_ALPHA, GL_ONE);
  DrawRoundedRectInternal(x, y, w, h, radius, color, color, 0, {0, 0, 0, 0}, 0.0f, 0, false, glowSigma);
  if (additive) glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void UiRenderer::DrawRadialGlow(float cx, float cy, float radius, const ColorRGBA& color,
                                bool additive, float falloffPow) {
  if (radius <= 0.5f || color.a <= 0.001f) return;
  static const float kUnitQuad[8] = {0.f, 0.f, 1.f, 0.f, 0.f, 1.f, 1.f, 1.f};
  if (additive) glBlendFunc(GL_SRC_ALPHA, GL_ONE);
  glUseProgram(progGlow_);
  glUniform4f(glGetUniformLocation(progGlow_, "uBounds"), cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);
  glUniform2f(glGetUniformLocation(progGlow_, "uScreen"), static_cast<float>(screenW_), static_cast<float>(screenH_));
  glUniform4f(glGetUniformLocation(progGlow_, "uColor"), color.r, color.g, color.b, color.a);
  glUniform1f(glGetUniformLocation(progGlow_, "uPow"), falloffPow);

  glBindVertexArray(vao_);
  glBindBuffer(GL_ARRAY_BUFFER, vbo_);
  glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(kUnitQuad), kUnitQuad);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  glBindVertexArray(0);
  if (additive) glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void UiRenderer::DrawLine(float x1, float y1, float x2, float y2, float thickness,
                          const ColorRGBA& color, const ColorRGBA* glowColor,
                          float glowThickness) {
  static const float kUnitQuad[8] = {0.f, 0.f, 1.f, 0.f, 0.f, 1.f, 1.f, 1.f};
  auto drawSeg = [&](float thick, float sigma, const ColorRGBA& col, bool add) {
    float rad = thick * 0.5f;
    float pad = rad + (sigma > 0.05f ? std::ceil(sigma * 3.05f) + 3.0f : 3.0f);
    float minX = std::min(x1, x2) - pad;
    float minY = std::min(y1, y2) - pad;
    float bw = std::max(4.0f, std::max(x1, x2) + pad - minX);
    float bh = std::max(4.0f, std::max(y1, y2) + pad - minY);

    if (add) glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glUseProgram(progLine_);
    glUniform4f(glGetUniformLocation(progLine_, "uBounds"), minX, minY, bw, bh);
    glUniform2f(glGetUniformLocation(progLine_, "uScreen"), static_cast<float>(screenW_), static_cast<float>(screenH_));
    glUniform2f(glGetUniformLocation(progLine_, "uA"), x1 - minX, y1 - minY);
    glUniform2f(glGetUniformLocation(progLine_, "uB"), x2 - minX, y2 - minY);
    glUniform1f(glGetUniformLocation(progLine_, "uRadius"), rad);
    glUniform1f(glGetUniformLocation(progLine_, "uGlowSigma"), sigma);
    glUniform4f(glGetUniformLocation(progLine_, "uColor"), col.r, col.g, col.b, col.a);

    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(kUnitQuad), kUnitQuad);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindVertexArray(0);
    if (add) glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  };

  if (glowColor && glowColor->a > 0.01f && glowThickness > thickness) {
    float sigma = std::max(1.5f, (glowThickness - thickness) * 0.42f);
    ColorRGBA gc = *glowColor;
    gc.a *= 0.62f;
    drawSeg(thickness, sigma, gc, true);
  }
  drawSeg(thickness, 0.0f, color, false);
}

void UiRenderer::DrawCircle(float cx, float cy, float radius, const ColorRGBA& fill,
                            const ColorRGBA& border, float borderW) {
  DrawRoundedRect(cx - radius, cy - radius, radius * 2.0f, radius * 2.0f, radius, fill, border, borderW, false);
}

void UiRenderer::DrawArc(float cx, float cy, float radius, float thickness,
                         float startAngleRad, float endAngleRad,
                         const ColorRGBA& color, bool roundedCaps,
                         const ColorRGBA* glowColor, float glowSpread,
                         const ColorRGBA* colorB, const ColorRGBA* colorC) {
  float sweep = endAngleRad - startAngleRad;
  if (sweep <= 0.0005f || radius <= 0.5f) return;
  if (sweep > 2.0f * kPi) sweep = 2.0f * kPi;

  bool has3Stop = (colorB != nullptr && colorC != nullptr);
  static const float kUnitQuad[8] = {0.f, 0.f, 1.f, 0.f, 0.f, 1.f, 1.f, 1.f};
  auto drawPass = [&](float thick, float sigma, const ColorRGBA& col, bool grad3, bool add) {
    float halfT = thick * 0.5f;
    float pad = (sigma > 0.05f) ? (std::ceil(sigma * 3.05f) + 4.0f) : 4.0f;
    float outer = radius + halfT + pad;
    float bx = cx - outer;
    float by = cy - outer;
    float sz = outer * 2.0f;

    if (add) glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glUseProgram(progArc_);
    glUniform4f(glGetUniformLocation(progArc_, "uBounds"), bx, by, sz, sz);
    glUniform2f(glGetUniformLocation(progArc_, "uScreen"), static_cast<float>(screenW_), static_cast<float>(screenH_));
    glUniform2f(glGetUniformLocation(progArc_, "uCenter"), outer, outer);
    glUniform1f(glGetUniformLocation(progArc_, "uRadius"), radius);
    glUniform1f(glGetUniformLocation(progArc_, "uHalfThick"), halfT);
    glUniform1f(glGetUniformLocation(progArc_, "uStartAng"), startAngleRad);
    glUniform1f(glGetUniformLocation(progArc_, "uSweepAng"), sweep);
    glUniform1i(glGetUniformLocation(progArc_, "uRoundCaps"), roundedCaps ? 1 : 0);
    glUniform1f(glGetUniformLocation(progArc_, "uGlowSigma"), sigma);
    glUniform4f(glGetUniformLocation(progArc_, "uColor"), col.r, col.g, col.b, col.a);
    glUniform1i(glGetUniformLocation(progArc_, "uGradMode"), grad3 ? 1 : 0);
    if (grad3) {
      glUniform4f(glGetUniformLocation(progArc_, "uColorB"), colorB->r, colorB->g, colorB->b, colorB->a);
      glUniform4f(glGetUniformLocation(progArc_, "uColorC"), colorC->r, colorC->g, colorC->b, colorC->a);
    } else {
      glUniform4f(glGetUniformLocation(progArc_, "uColorB"), col.r, col.g, col.b, col.a);
      glUniform4f(glGetUniformLocation(progArc_, "uColorC"), col.r, col.g, col.b, col.a);
    }
    glUniform1f(glGetUniformLocation(progArc_, "uSize"), sz * 2.0f);

    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(kUnitQuad), kUnitQuad);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindVertexArray(0);
    if (add) glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  };

  if (glowColor && glowColor->a > 0.01f && glowSpread > 0.5f) {
    float sigma = std::max(1.5f, glowSpread * 0.48f);
    ColorRGBA gc = *glowColor;
    gc.a *= 0.68f;
    drawPass(thickness, sigma, gc, false, true);
  }
  drawPass(thickness, 0.0f, color, has3Stop, false);
}

void UiRenderer::DrawDashedCircle(float cx, float cy, float radius, float thickness,
                                  int segments, float dashRatio, const ColorRGBA& color) {
  if (segments <= 0) return;
  float step = (2.0f * kPi) / static_cast<float>(segments);
  float sweep = step * std::clamp(dashRatio, 0.1f, 0.9f);
  for (int i = 0; i < segments; ++i) {
    float a0 = i * step;
    DrawArc(cx, cy, radius, thickness, a0, a0 + sweep, color, false, nullptr, 0.0f);
  }
}

void UiRenderer::DrawPolygon(const Vec2* pts, int count, const ColorRGBA& color, bool additive) {
  if (!pts || count < 3 || color.a <= 0.001f) return;
  int clampedCount = std::min(count, 64);
  std::vector<float> buf(clampedCount * 2);
  for (int i = 0; i < clampedCount; ++i) {
    buf[i * 2] = pts[i].x;
    buf[i * 2 + 1] = pts[i].y;
  }
  if (additive) glBlendFunc(GL_SRC_ALPHA, GL_ONE);
  glUseProgram(progPoly_);
  glUniform2f(glGetUniformLocation(progPoly_, "uScreen"), static_cast<float>(screenW_), static_cast<float>(screenH_));
  glUniform4f(glGetUniformLocation(progPoly_, "uColor"), color.r, color.g, color.b, color.a);

  glBindVertexArray(vao_);
  glBindBuffer(GL_ARRAY_BUFFER, vbo_);
  glBufferSubData(GL_ARRAY_BUFFER, 0, buf.size() * sizeof(float), buf.data());
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
  glDrawArrays(GL_TRIANGLE_FAN, 0, clampedCount);
  glBindVertexArray(0);
  if (additive) glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void UiRenderer::DrawPolygonSdf(const Vec2* pts, int count, const ColorRGBA& color,
                                float glowSigma, bool additive,
                                float mirrorOriginY, float mirrorFadeH) {
  if (!pts || count < 3 || count > 6 || color.a <= 0.001f) return;

  float minX = pts[0].x, maxX = pts[0].x;
  float minY = pts[0].y, maxY = pts[0].y;
  float cx = 0.0f, cy = 0.0f;
  float flatPts[12] = {};
  for (int i = 0; i < count; ++i) {
    minX = std::min(minX, pts[i].x);
    maxX = std::max(maxX, pts[i].x);
    minY = std::min(minY, pts[i].y);
    maxY = std::max(maxY, pts[i].y);
    cx += pts[i].x;
    cy += pts[i].y;
    flatPts[i * 2] = pts[i].x;
    flatPts[i * 2 + 1] = pts[i].y;
  }
  cx /= static_cast<float>(count);
  cy /= static_cast<float>(count);

  Vec2 e0{pts[1].x - pts[0].x, pts[1].y - pts[0].y};
  Vec2 w0{cx - pts[0].x, cy - pts[0].y};
  float winding = ((e0.x * w0.y - e0.y * w0.x) >= 0.0f) ? 1.0f : -1.0f;

  float pad = (glowSigma > 0.05f) ? (std::ceil(glowSigma * 3.05f) + 2.0f) : 2.0f;
  float bx = minX - pad;
  float by = minY - pad;
  float bw = std::max(2.0f, (maxX - minX) + pad * 2.0f);
  float bh = std::max(2.0f, (maxY - minY) + pad * 2.0f);

  static const float kUnitQuad[8] = {0.f, 0.f, 1.f, 0.f, 0.f, 1.f, 1.f, 1.f};
  if (additive) glBlendFunc(GL_SRC_ALPHA, GL_ONE);
  glUseProgram(progPolySdf_);
  glUniform4f(glGetUniformLocation(progPolySdf_, "uBounds"), bx, by, bw, bh);
  glUniform2f(glGetUniformLocation(progPolySdf_, "uScreen"), static_cast<float>(screenW_), static_cast<float>(screenH_));
  glUniform2fv(glGetUniformLocation(progPolySdf_, "uPts"), 6, flatPts);
  glUniform1i(glGetUniformLocation(progPolySdf_, "uPtCount"), count);
  glUniform1f(glGetUniformLocation(progPolySdf_, "uWinding"), winding);
  glUniform1f(glGetUniformLocation(progPolySdf_, "uGlowSigma"), glowSigma);
  glUniform1f(glGetUniformLocation(progPolySdf_, "uMirrorOriginY"), mirrorOriginY);
  glUniform1f(glGetUniformLocation(progPolySdf_, "uMirrorFadeH"), mirrorFadeH);
  glUniform4f(glGetUniformLocation(progPolySdf_, "uColor"), color.r, color.g, color.b, color.a);

  glBindVertexArray(vao_);
  glBindBuffer(GL_ARRAY_BUFFER, vbo_);
  glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(kUnitQuad), kUnitQuad);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  glBindVertexArray(0);
  if (additive) glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

UiIcon UiRenderer::MapWmoToIcon(int wmoCode, bool isDay) const {
  if (wmoCode == 0) return isDay ? UiIcon::Sun : UiIcon::Moon;
  if (wmoCode >= 1 && wmoCode <= 2) return isDay ? UiIcon::CloudSun : UiIcon::Cloud;
  if (wmoCode == 3) return UiIcon::Cloud;
  if (wmoCode == 45 || wmoCode == 48) return UiIcon::CloudFog;
  if ((wmoCode >= 51 && wmoCode <= 67) || (wmoCode >= 80 && wmoCode <= 82)) return UiIcon::CloudRain;
  if ((wmoCode >= 71 && wmoCode <= 77) || wmoCode == 85 || wmoCode == 86) return UiIcon::CloudSnow;
  if (wmoCode >= 95) return UiIcon::CloudLightning;
  return UiIcon::CloudSun;
}

void UiRenderer::DrawIcon(UiIcon icon, float cx, float cy, float size, const ColorRGBA& color,
                          const ColorRGBA* glowColor) {
  float s = size * 0.5f;
  float lw = std::max(1.5f, size * 0.088f);

  auto line = [&](float x1, float y1, float x2, float y2, const ColorRGBA& c, float tScale = 1.0f) {
    DrawLine(cx + x1 * s, cy + y1 * s, cx + x2 * s, cy + y2 * s, lw * tScale, c, glowColor,
             glowColor ? lw * tScale * 2.2f : 0.0f);
  };

  // Crisp Lucide 2px-stroke outline cloud (flat bottom + 3 clean upper arcs)
  auto drawCloud = [&](float ox, float oy, float sc, const ColorRGBA& c) {
    float bx = cx + ox * s;
    float by = cy + oy * s;
    float w = lw * 0.96f;
    float xL = bx - s * 0.40f * sc;
    float xR = bx + s * 0.42f * sc;
    float yBot = by + s * 0.30f * sc;
    // Flat base stroke
    DrawLine(xL, yBot, xR, yBot, w, c, glowColor, glowColor ? w * 2.1f : 0.0f);
    // Left bump arc (from bottom 90° around to top-left ~290°)
    DrawArc(xL, yBot - s * 0.24f * sc, s * 0.24f * sc, w, kPi * 0.5f, kPi * 1.62f,
            c, true, glowColor, glowColor ? w * 1.8f : 0.0f);
    // Main upper center dome arc
    DrawArc(bx - s * 0.06f * sc, yBot - s * 0.34f * sc, s * 0.34f * sc, w, kPi * 1.08f, kPi * 1.98f,
            c, true, glowColor, glowColor ? w * 1.8f : 0.0f);
    // Right shoulder arc (from ~265° around down to 90°)
    DrawArc(xR, yBot - s * 0.22f * sc, s * 0.22f * sc, w, -kPi * 0.55f, kPi * 0.5f,
            c, true, glowColor, glowColor ? w * 1.8f : 0.0f);
  };

  if (glowColor && glowColor->a > 0.05f) {
    DrawRadialGlow(cx, cy, size * 0.80f, {glowColor->r, glowColor->g, glowColor->b, glowColor->a * 0.28f}, true, 2.0f);
  }

  switch (icon) {
    case UiIcon::Sun: {
      DrawArc(cx, cy, s * 0.44f, lw, 0.0f, 2.0f * kPi, color, true, glowColor, lw * 1.8f);
      for (int i = 0; i < 8; ++i) {
        float a = static_cast<float>(i) * kPi * 0.25f;
        line(std::cos(a) * 0.64f, std::sin(a) * 0.64f, std::cos(a) * 0.92f, std::sin(a) * 0.92f, color, 0.9f);
      }
      break;
    }
    case UiIcon::Moon: {
      DrawArc(cx, cy, s * 0.56f, lw, 0.7f, 4.9f, color, true, glowColor, lw * 1.6f);
      DrawArc(cx + s * 0.22f, cy - s * 0.16f, s * 0.40f, lw * 0.85f, 1.35f, 4.25f, color, true, nullptr, 0.f);
      break;
    }
    case UiIcon::CloudSun: {
      ColorRGBA sunCol{1.0f, 0.80f, 0.30f, color.a};
      float sx = cx + s * 0.30f, sy = cy - s * 0.30f;
      DrawArc(sx, sy, s * 0.25f, lw * 0.9f, -kPi * 1.15f, kPi * 0.45f, sunCol, true);
      for (int i = 0; i < 5; ++i) {
        float a = -kPi * 0.95f + static_cast<float>(i) * (kPi * 0.34f);
        DrawLine(sx + std::cos(a) * s * 0.36f, sy + std::sin(a) * s * 0.36f,
                 sx + std::cos(a) * s * 0.50f, sy + std::sin(a) * s * 0.50f, lw * 0.85f, sunCol);
      }
      drawCloud(-0.10f, 0.14f, 0.95f, color);
      break;
    }
    case UiIcon::Cloud: {
      drawCloud(0.0f, 0.04f, 1.04f, color);
      break;
    }
    case UiIcon::CloudRain: {
      drawCloud(0.0f, -0.14f, 0.94f, color);
      ColorRGBA rainCol{0.35f, 0.82f, 1.0f, color.a};
      line(-0.34f, 0.34f, -0.44f, 0.78f, rainCol, 0.95f);
      line(0.02f, 0.34f, -0.08f, 0.78f, rainCol, 0.95f);
      line(0.36f, 0.34f, 0.26f, 0.78f, rainCol, 0.95f);
      break;
    }
    case UiIcon::CloudLightning: {
      drawCloud(0.0f, -0.18f, 0.93f, color);
      ColorRGBA boltCol{1.0f, 0.82f, 0.26f, color.a};
      line(0.08f, 0.22f, -0.14f, 0.54f, boltCol, 1.05f);
      line(-0.14f, 0.54f, 0.14f, 0.54f, boltCol, 1.05f);
      line(0.14f, 0.54f, -0.08f, 0.90f, boltCol, 1.05f);
      break;
    }
    case UiIcon::CloudSnow: {
      drawCloud(0.0f, -0.14f, 0.94f, color);
      ColorRGBA snowCol{0.82f, 0.94f, 1.0f, color.a};
      DrawCircle(cx - s * 0.34f, cy + s * 0.54f, lw * 0.9f, snowCol, {0, 0, 0, 0}, 0.f);
      DrawCircle(cx, cy + s * 0.68f, lw * 0.9f, snowCol, {0, 0, 0, 0}, 0.f);
      DrawCircle(cx + s * 0.34f, cy + s * 0.54f, lw * 0.9f, snowCol, {0, 0, 0, 0}, 0.f);
      break;
    }
    case UiIcon::CloudFog: {
      drawCloud(0.0f, -0.18f, 0.92f, color);
      line(-0.62f, 0.42f, 0.62f, 0.42f, color, 0.9f);
      line(-0.48f, 0.68f, 0.48f, 0.68f, color, 0.9f);
      break;
    }
    case UiIcon::Layers: {
      line(0.f, -0.78f, 0.82f, -0.34f, color, 0.92f);
      line(0.82f, -0.34f, 0.f, 0.10f, color, 0.92f);
      line(0.f, 0.10f, -0.82f, -0.34f, color, 0.92f);
      line(-0.82f, -0.34f, 0.f, -0.78f, color, 0.92f);
      line(-0.78f, 0.08f, 0.f, 0.50f, color, 0.92f);
      line(0.f, 0.50f, 0.78f, 0.08f, color, 0.92f);
      line(-0.78f, 0.46f, 0.f, 0.86f, color, 0.92f);
      line(0.f, 0.86f, 0.78f, 0.46f, color, 0.92f);
      break;
    }
    case UiIcon::Palette: {
      DrawArc(cx, cy, s * 0.74f, lw, 0.4f, 5.5f, color, true, glowColor, lw);
      DrawCircle(cx - s * 0.28f, cy - s * 0.22f, lw * 0.9f, color, {0, 0, 0, 0}, 0.f);
      DrawCircle(cx + s * 0.08f, cy - s * 0.36f, lw * 0.9f, color, {0, 0, 0, 0}, 0.f);
      DrawCircle(cx + s * 0.36f, cy - s * 0.08f, lw * 0.9f, color, {0, 0, 0, 0}, 0.f);
      DrawCircle(cx + s * 0.22f, cy + s * 0.32f, lw * 1.15f, color, {0, 0, 0, 0}, 0.f);
      break;
    }
    case UiIcon::Clock: {
      DrawArc(cx, cy, s * 0.76f, lw, 0.f, 2.0f * kPi, color, true, glowColor, lw);
      line(0.f, 0.f, 0.f, -0.44f, color, 0.95f);
      line(0.f, 0.f, 0.36f, 0.20f, color, 0.95f);
      break;
    }
    case UiIcon::Calendar: {
      DrawRoundedRect(cx - s * 0.76f, cy - s * 0.58f, s * 1.52f, s * 1.38f, s * 0.22f, {0, 0, 0, 0}, color, lw);
      line(-0.72f, -0.14f, 0.72f, -0.14f, color, 0.9f);
      line(-0.34f, -0.82f, -0.34f, -0.42f, color, 1.0f);
      line(0.34f, -0.82f, 0.34f, -0.42f, color, 1.0f);
      break;
    }
    case UiIcon::Timer: {
      DrawArc(cx, cy + s * 0.10f, s * 0.68f, lw, 0.f, 2.0f * kPi, color, true, glowColor, lw);
      line(-0.24f, -0.82f, 0.24f, -0.82f, color, 1.0f);
      line(0.f, 0.10f, 0.32f, -0.22f, color, 0.95f);
      line(0.56f, -0.46f, 0.74f, -0.64f, color, 0.95f);
      break;
    }
    case UiIcon::Hourglass: {
      line(-0.56f, -0.78f, 0.56f, -0.78f, color, 1.0f);
      line(-0.56f, 0.78f, 0.56f, 0.78f, color, 1.0f);
      line(-0.46f, -0.78f, 0.46f, 0.78f, color, 0.9f);
      line(0.46f, -0.78f, -0.46f, 0.78f, color, 0.9f);
      break;
    }
    case UiIcon::AlarmClock: {
      DrawArc(cx, cy + s * 0.08f, s * 0.68f, lw, 0.f, 2.0f * kPi, color, true, glowColor, lw);
      line(0.f, 0.08f, 0.f, -0.32f, color, 0.9f);
      line(0.f, 0.08f, 0.28f, 0.24f, color, 0.9f);
      line(-0.68f, -0.58f, -0.38f, -0.84f, color, 1.05f);
      line(0.38f, -0.84f, 0.68f, -0.58f, color, 1.05f);
      break;
    }
    case UiIcon::Globe: {
      DrawArc(cx, cy, s * 0.76f, lw, 0.f, 2.0f * kPi, color, true, glowColor, lw);
      line(-0.74f, 0.f, 0.74f, 0.f, color, 0.8f);
      line(0.f, -0.74f, 0.f, 0.74f, color, 0.8f);
      DrawArc(cx - s * 0.48f, cy, s * 0.68f, lw * 0.8f, -0.85f, 0.85f, color, true);
      DrawArc(cx + s * 0.48f, cy, s * 0.68f, lw * 0.8f, kPi - 0.85f, kPi + 0.85f, color, true);
      break;
    }
    case UiIcon::Volume2: {
      Vec2 cone[4] = {{cx - s * 0.72f, cy - s * 0.24f}, {cx - s * 0.24f, cy - s * 0.54f},
                      {cx - s * 0.24f, cy + s * 0.54f}, {cx - s * 0.72f, cy + s * 0.24f}};
      DrawPolygon(cone, 4, color);
      DrawArc(cx - s * 0.14f, cy, s * 0.42f, lw * 0.9f, -0.72f, 0.72f, color, true);
      DrawArc(cx - s * 0.14f, cy, s * 0.72f, lw * 0.9f, -0.78f, 0.78f, color, true);
      break;
    }
    case UiIcon::VolumeX: {
      Vec2 cone[4] = {{cx - s * 0.72f, cy - s * 0.24f}, {cx - s * 0.24f, cy - s * 0.54f},
                      {cx - s * 0.24f, cy + s * 0.54f}, {cx - s * 0.72f, cy + s * 0.24f}};
      DrawPolygon(cone, 4, color);
      line(0.14f, -0.32f, 0.72f, 0.32f, color, 0.95f);
      line(0.72f, -0.32f, 0.14f, 0.32f, color, 0.95f);
      break;
    }
    case UiIcon::SlidersHorizontal: {
      line(-0.78f, -0.46f, 0.78f, -0.46f, color, 0.9f);
      line(-0.78f, 0.0f, 0.78f, 0.0f, color, 0.9f);
      line(-0.78f, 0.46f, 0.78f, 0.46f, color, 0.9f);
      DrawCircle(cx - s * 0.24f, cy - s * 0.46f, lw * 1.15f, color, {0, 0, 0, 0}, 0.f);
      DrawCircle(cx + s * 0.32f, cy, lw * 1.15f, color, {0, 0, 0, 0}, 0.f);
      DrawCircle(cx - s * 0.12f, cy + s * 0.46f, lw * 1.15f, color, {0, 0, 0, 0}, 0.f);
      break;
    }
    case UiIcon::Leaf: {
      DrawArc(cx - s * 0.18f, cy + s * 0.16f, s * 0.68f, lw, -1.3f, 0.35f, color, true);
      DrawArc(cx + s * 0.18f, cy - s * 0.16f, s * 0.68f, lw, 1.85f, 3.5f, color, true);
      line(-0.62f, 0.66f, 0.42f, -0.42f, color, 0.95f);
      break;
    }
    case UiIcon::Play: {
      Vec2 tri[3] = {{cx - s * 0.42f, cy - s * 0.66f}, {cx + s * 0.68f, cy}, {cx - s * 0.42f, cy + s * 0.66f}};
      DrawPolygon(tri, 3, color);
      break;
    }
    case UiIcon::Pause: {
      DrawRoundedRect(cx - s * 0.52f, cy - s * 0.60f, s * 0.34f, s * 1.20f, s * 0.12f, color, {0, 0, 0, 0}, 0.f);
      DrawRoundedRect(cx + s * 0.18f, cy - s * 0.60f, s * 0.34f, s * 1.20f, s * 0.12f, color, {0, 0, 0, 0}, 0.f);
      break;
    }
    case UiIcon::Flag: {
      line(-0.46f, -0.76f, -0.46f, 0.78f, color, 1.0f);
      DrawRoundedRect(cx - s * 0.42f, cy - s * 0.72f, s * 1.02f, s * 0.64f, s * 0.12f, color, {0, 0, 0, 0}, 0.f);
      break;
    }
    case UiIcon::RotateCcw: {
      DrawArc(cx, cy, s * 0.62f, lw, 0.45f, 5.15f, color, true);
      line(-0.56f, -0.68f, -0.56f, -0.18f, color, 0.95f);
      line(-0.56f, -0.18f, -0.08f, -0.18f, color, 0.95f);
      break;
    }
    case UiIcon::ChevronUp: {
      line(-0.58f, 0.24f, 0.f, -0.34f, color, 1.05f);
      line(0.f, -0.34f, 0.58f, 0.24f, color, 1.05f);
      break;
    }
    case UiIcon::ChevronDown: {
      line(-0.58f, -0.24f, 0.f, 0.34f, color, 1.05f);
      line(0.f, 0.34f, 0.58f, -0.24f, color, 1.05f);
      break;
    }
    case UiIcon::ChevronLeft: {
      line(0.28f, -0.58f, -0.30f, 0.f, color, 1.05f);
      line(-0.30f, 0.f, 0.28f, 0.58f, color, 1.05f);
      break;
    }
    case UiIcon::ChevronRight: {
      line(-0.28f, -0.58f, 0.30f, 0.f, color, 1.05f);
      line(0.30f, 0.f, -0.28f, 0.58f, color, 1.05f);
      break;
    }
    case UiIcon::Plus: {
      line(-0.62f, 0.f, 0.62f, 0.f, color, 1.1f);
      line(0.f, -0.62f, 0.f, 0.62f, color, 1.1f);
      break;
    }
    case UiIcon::Trash2: {
      line(-0.64f, -0.50f, 0.64f, -0.50f, color, 0.95f);
      line(-0.24f, -0.76f, 0.24f, -0.76f, color, 0.95f);
      DrawRoundedRect(cx - s * 0.48f, cy - s * 0.42f, s * 0.96f, s * 1.16f, s * 0.16f, {0, 0, 0, 0}, color, lw * 0.95f);
      line(-0.18f, -0.14f, -0.18f, 0.46f, color, 0.85f);
      line(0.18f, -0.14f, 0.18f, 0.46f, color, 0.85f);
      break;
    }
    case UiIcon::Bell:
    case UiIcon::BellRing: {
      DrawArc(cx, cy + s * 0.04f, s * 0.46f, lw, kPi, 2.0f * kPi, color, true);
      line(-0.46f, 0.04f, -0.64f, 0.44f, color, 0.95f);
      line(0.46f, 0.04f, 0.64f, 0.44f, color, 0.95f);
      line(-0.68f, 0.44f, 0.68f, 0.44f, color, 1.0f);
      DrawCircle(cx, cy + s * 0.68f, lw * 0.95f, color, {0, 0, 0, 0}, 0.f);
      if (icon == UiIcon::BellRing) {
        DrawArc(cx, cy, s * 0.84f, lw * 0.85f, -0.65f, 0.25f, color, true);
        DrawArc(cx, cy, s * 0.84f, lw * 0.85f, kPi - 0.25f, kPi + 0.65f, color, true);
      }
      break;
    }
    case UiIcon::Music2: {
      DrawCircle(cx - s * 0.34f, cy + s * 0.48f, s * 0.22f, color, {0, 0, 0, 0}, 0.f);
      DrawCircle(cx + s * 0.34f, cy + s * 0.34f, s * 0.22f, color, {0, 0, 0, 0}, 0.f);
      line(-0.14f, 0.46f, -0.14f, -0.58f, color, 0.95f);
      line(0.54f, 0.32f, 0.54f, -0.72f, color, 0.95f);
      line(-0.14f, -0.58f, 0.54f, -0.72f, color, 1.15f);
      break;
    }
    case UiIcon::MapPin: {
      DrawArc(cx, cy - s * 0.16f, s * 0.46f, lw, 0.f, 2.0f * kPi, color, true, glowColor, lw);
      line(-0.40f, 0.04f, 0.f, 0.82f, color, 0.95f);
      line(0.40f, 0.04f, 0.f, 0.82f, color, 0.95f);
      DrawCircle(cx, cy - s * 0.16f, lw * 0.9f, color, {0, 0, 0, 0}, 0.f);
      break;
    }
    case UiIcon::Search: {
      DrawArc(cx - s * 0.14f, cy - s * 0.14f, s * 0.50f, lw, 0.f, 2.0f * kPi, color, true);
      line(0.24f, 0.24f, 0.72f, 0.72f, color, 1.1f);
      break;
    }
    case UiIcon::RefreshCw: {
      DrawArc(cx, cy, s * 0.62f, lw, 0.6f, 5.45f, color, true);
      line(0.52f, -0.68f, 0.52f, -0.18f, color, 0.95f);
      line(0.52f, -0.18f, 0.04f, -0.18f, color, 0.95f);
      break;
    }
    case UiIcon::ArrowLeft: {
      line(-0.64f, 0.f, 0.66f, 0.f, color, 1.0f);
      line(-0.18f, -0.46f, -0.64f, 0.f, color, 1.0f);
      line(-0.64f, 0.f, -0.18f, 0.46f, color, 1.0f);
      break;
    }
    case UiIcon::Check: {
      line(-0.62f, 0.06f, -0.16f, 0.52f, color, 1.15f);
      line(-0.16f, 0.52f, 0.68f, -0.44f, color, 1.15f);
      break;
    }
    case UiIcon::Droplets: {
      DrawArc(cx, cy + s * 0.20f, s * 0.46f, lw, -0.3f, kPi + 0.3f, color, true);
      line(-0.44f, 0.08f, 0.f, -0.74f, color, 0.95f);
      line(0.44f, 0.08f, 0.f, -0.74f, color, 0.95f);
      break;
    }
    case UiIcon::Wind: {
      line(-0.74f, -0.26f, 0.42f, -0.26f, color, 0.95f);
      DrawArc(cx + s * 0.42f, cy - s * 0.46f, s * 0.20f, lw * 0.9f, -1.6f, 1.6f, color, true);
      line(-0.74f, 0.16f, 0.62f, 0.16f, color, 0.95f);
      DrawArc(cx + s * 0.62f, cy + s * 0.36f, s * 0.20f, lw * 0.9f, -1.6f, 1.6f, color, true);
      break;
    }
    case UiIcon::Eye: {
      DrawArc(cx, cy + s * 0.35f, s * 0.85f, lw, 3.85f, 5.58f, color, true);
      DrawArc(cx, cy - s * 0.35f, s * 0.85f, lw, 0.72f, 2.42f, color, true);
      DrawCircle(cx, cy, s * 0.22f, color, {0, 0, 0, 0}, 0.f);
      break;
    }
    case UiIcon::EyeOff: {
      DrawArc(cx, cy + s * 0.35f, s * 0.85f, lw, 3.85f, 5.58f, color, true);
      line(-0.68f, -0.58f, 0.68f, 0.58f, color, 1.0f);
      break;
    }
    case UiIcon::Sparkles: {
      line(0.f, -0.76f, 0.f, 0.76f, color, 0.95f);
      line(-0.76f, 0.f, 0.76f, 0.f, color, 0.95f);
      line(0.46f, -0.68f, 0.46f, -0.32f, color, 0.75f);
      line(0.28f, -0.50f, 0.64f, -0.50f, color, 0.75f);
      break;
    }
    case UiIcon::Gamepad2: {
      DrawRoundedRect(cx - s * 0.82f, cy - s * 0.44f, s * 1.64f, s * 0.92f, s * 0.44f, {0, 0, 0, 0}, color, lw);
      line(-0.46f, -0.14f, -0.46f, 0.18f, color, 0.9f);
      line(-0.62f, 0.02f, -0.30f, 0.02f, color, 0.9f);
      DrawCircle(cx + s * 0.36f, cy - s * 0.10f, lw * 0.75f, color, {0, 0, 0, 0}, 0.f);
      DrawCircle(cx + s * 0.54f, cy + s * 0.12f, lw * 0.75f, color, {0, 0, 0, 0}, 0.f);
      break;
    }
    case UiIcon::HelpCircle: {
      DrawArc(cx, cy, s * 0.76f, lw, 0.f, 2.0f * kPi, color, true);
      DrawArc(cx, cy - s * 0.16f, s * 0.24f, lw * 0.9f, 3.0f, 6.2f, color, true);
      line(0.f, 0.08f, 0.f, 0.22f, color, 0.9f);
      DrawCircle(cx, cy + s * 0.44f, lw * 0.75f, color, {0, 0, 0, 0}, 0.f);
      break;
    }
    case UiIcon::Info: {
      DrawArc(cx, cy, s * 0.76f, lw, 0.f, 2.0f * kPi, color, true);
      DrawCircle(cx, cy - s * 0.36f, lw * 0.78f, color, {0, 0, 0, 0}, 0.f);
      line(0.f, -0.06f, 0.f, 0.44f, color, 1.0f);
      break;
    }
    case UiIcon::X: {
      line(-0.56f, -0.56f, 0.56f, 0.56f, color, 1.05f);
      line(0.56f, -0.56f, -0.56f, 0.56f, color, 1.05f);
      break;
    }
    case UiIcon::BatteryCharging: {
      line(0.12f, -0.76f, -0.34f, 0.04f, color, 1.05f);
      line(-0.34f, 0.04f, 0.34f, 0.04f, color, 1.05f);
      line(0.34f, 0.04f, -0.12f, 0.76f, color, 1.05f);
      break;
    }
  }
}

const UiRenderer::Glyph& UiRenderer::GetGlyph(uint32_t codepoint, int pxSize, FontFamily font) {
  uint64_t styleBits = static_cast<uint64_t>(font) & 0x7ULL;
  uint64_t key = (static_cast<uint64_t>(codepoint) << 19) |
                 (static_cast<uint64_t>(pxSize & 0xFFFF) << 3) |
                 styleBits;
  auto it = glyphCache_.find(key);
  if (it != glyphCache_.end()) return it->second;

  FT_Face face = faceRegular_;
  if (font == FontFamily::Bold) face = faceBold_;
  else if (font == FontFamily::Display) face = faceDisplay_;
  else if (font == FontFamily::Glass) face = faceGlass_;
  else if (font == FontFamily::GlassSemi) face = faceGlassSemi_;
  else if (font == FontFamily::GlassRegular) face = faceGlassRegular_;

  if (face && codepoint != ' ' && FT_Get_Char_Index(face, codepoint) == 0) {
    if ((font == FontFamily::GlassSemi || font == FontFamily::GlassRegular) &&
        faceGlass_ && FT_Get_Char_Index(faceGlass_, codepoint) != 0) {
      face = faceGlass_;
    } else if (faceBold_ && FT_Get_Char_Index(faceBold_, codepoint) != 0) {
      face = faceBold_;
    } else if (faceRegular_ && FT_Get_Char_Index(faceRegular_, codepoint) != 0) {
      face = faceRegular_;
    }
  }

  Glyph g;
  if (face) {
    FT_Set_Pixel_Sizes(face, 0, static_cast<FT_UInt>(pxSize));
    if (FT_Load_Char(face, codepoint, FT_LOAD_RENDER) == 0) {
      FT_GlyphSlot slot = face->glyph;
      g.w = static_cast<int>(slot->bitmap.width);
      g.h = static_cast<int>(slot->bitmap.rows);
      g.bearingX = slot->bitmap_left;
      g.bearingY = slot->bitmap_top;
      g.advance = static_cast<int>(slot->advance.x >> 6);
      if (g.w > 0 && g.h > 0) {
        glGenTextures(1, &g.tex);
        glBindTexture(GL_TEXTURE_2D, g.tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, g.w, g.h, 0, GL_RED, GL_UNSIGNED_BYTE, slot->bitmap.buffer);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

        // Separable 2D Gaussian blurred aura texture for smooth hardware-quality glyph glows
        if (pxSize >= 12) {
          float sigma = std::clamp(static_cast<float>(pxSize) * 0.085f, 2.2f, 9.5f);
          int pad = std::clamp(static_cast<int>(std::ceil(sigma * 2.4f)), 6, 22);
          int gw = g.w + pad * 2;
          int gh = g.h + pad * 2;
          int kRad = std::clamp(static_cast<int>(std::ceil(sigma * 2.5f)), 4, 24);
          std::vector<float> kernel(kRad * 2 + 1);
          float kSum = 0.0f;
          for (int k = -kRad; k <= kRad; ++k) {
            float v = std::exp(-(static_cast<float>(k * k)) / (2.0f * sigma * sigma));
            kernel[k + kRad] = v;
            kSum += v;
          }
          for (float& kv : kernel) kv /= kSum;

          std::vector<float> tmpBuf(gw * gh, 0.0f);
          const unsigned char* src = slot->bitmap.buffer;
          for (int yy = 0; yy < g.h; ++yy) {
            int dstY = yy + pad;
            for (int xx = 0; xx < gw; ++xx) {
              float acc = 0.0f;
              for (int k = -kRad; k <= kRad; ++k) {
                int sx = (xx - pad) + k;
                if (sx >= 0 && sx < g.w) {
                  acc += (static_cast<float>(src[yy * g.w + sx]) / 255.0f) * kernel[k + kRad];
                }
              }
              tmpBuf[dstY * gw + xx] = acc;
            }
          }

          std::vector<unsigned char> glowBuf(gw * gh, 0);
          for (int yy = 0; yy < gh; ++yy) {
            for (int xx = 0; xx < gw; ++xx) {
              float acc = 0.0f;
              for (int k = -kRad; k <= kRad; ++k) {
                int sy = yy + k;
                if (sy >= 0 && sy < gh) {
                  acc += tmpBuf[sy * gw + xx] * kernel[k + kRad];
                }
              }
              glowBuf[yy * gw + xx] = static_cast<unsigned char>(std::clamp(acc * 1.48f * 255.0f, 0.0f, 255.0f));
            }
          }

          g.glowW = gw;
          g.glowH = gh;
          g.glowPad = pad;
          glGenTextures(1, &g.glowTex);
          glBindTexture(GL_TEXTURE_2D, g.glowTex);
          glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, gw, gh, 0, GL_RED, GL_UNSIGNED_BYTE, glowBuf.data());
          glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
          glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
          glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
          glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        }
      }
    }
  }
  auto [ins, _] = glyphCache_.emplace(key, g);
  return ins->second;
}

float UiRenderer::MeasureText(const std::string& utf8, int pxSize, FontFamily font) {
  float width = 0.0f;
  size_t i = 0;
  while (i < utf8.size()) {
    uint32_t cp = NextUtf8(utf8, i);
    const Glyph& g = GetGlyph(cp, pxSize, font);
    width += static_cast<float>(g.advance);
  }
  return width;
}

float UiRenderer::MeasureText(const std::string& utf8, int pxSize, bool bold, bool displayFont) {
  FontFamily f = displayFont ? FontFamily::Display : (bold ? FontFamily::Bold : FontFamily::Regular);
  return MeasureText(utf8, pxSize, f);
}

void UiRenderer::DrawTextCore(const std::string& utf8, float penX, float baseY, int pxSize,
                              FontFamily font, const ColorRGBA& cA, const ColorRGBA& cB,
                              bool vertGrad, bool horizGrad, float gradMinX, float gradMaxX,
                              float gradMinY, float gradMaxY, float mirrorOriginY, float mirrorScaleY,
                              float mirrorFadeHeight, bool mirrorClip,
                              bool useGlowTex, float glowExpand) {
  glUseProgram(progText_);
  glUniform2f(glGetUniformLocation(progText_, "uScreen"), static_cast<float>(screenW_), static_cast<float>(screenH_));
  glUniform4f(glGetUniformLocation(progText_, "uColorA"), cA.r, cA.g, cA.b, cA.a);
  glUniform4f(glGetUniformLocation(progText_, "uColorB"), cB.r, cB.g, cB.b, cB.a);
  glUniform4f(glGetUniformLocation(progText_, "uColor2"), cB.r, cB.g, cB.b, cB.a);
  glUniform4f(glGetUniformLocation(progText_, "uColor3"), cB.r, cB.g, cB.b, cB.a);
  glUniform4f(glGetUniformLocation(progText_, "uSweepStops"), 0.0f, 0.33f, 0.66f, 1.0f);
  glUniform1i(glGetUniformLocation(progText_, "uGradMode"), vertGrad ? 1 : (horizGrad ? 2 : 0));
  glUniform4f(glGetUniformLocation(progText_, "uGradBounds"), gradMinX, gradMaxX, gradMinY, gradMaxY);
  glUniform1f(glGetUniformLocation(progText_, "uMirrorOriginY"), mirrorOriginY);
  glUniform1f(glGetUniformLocation(progText_, "uMirrorFadeH"), mirrorClip ? mirrorFadeHeight : 0.0f);
  glActiveTexture(GL_TEXTURE0);
  glUniform1i(glGetUniformLocation(progText_, "uGlyph"), 0);
  glBindVertexArray(vao_);
  glBindBuffer(GL_ARRAY_BUFFER, vbo_);

  float curX = penX;
  size_t i = 0;
  while (i < utf8.size()) {
    uint32_t cp = NextUtf8(utf8, i);
    const Glyph& g = GetGlyph(cp, pxSize, font);
    bool glowPass = (useGlowTex && g.glowTex != 0);
    GLuint texId = glowPass ? g.glowTex : g.tex;
    if (texId && g.w > 0 && g.h > 0) {
      float pad = glowPass ? (static_cast<float>(g.glowPad) + glowExpand) : 0.0f;
      float w = glowPass ? (static_cast<float>(g.glowW) + 2.0f * glowExpand) : static_cast<float>(g.w);
      float h = glowPass ? (static_cast<float>(g.glowH) + 2.0f * glowExpand) : static_cast<float>(g.h);
      float xpos = curX + static_cast<float>(g.bearingX) - pad;
      float bearingY = static_cast<float>(g.bearingY) + pad;
      float quad[16];
      if (mirrorClip) {
        float glyphTopFromBase = bearingY;
        float glyphBotFromBase = bearingY - h;
        float fyTop = mirrorOriginY + glyphTopFromBase * mirrorScaleY;
        float fyBot = mirrorOriginY + glyphBotFromBase * mirrorScaleY;
        float tmp[16] = {
            xpos,     fyBot, 0.0f, 1.0f,
            xpos + w, fyBot, 1.0f, 1.0f,
            xpos,     fyTop, 0.0f, 0.0f,
            xpos + w, fyTop, 1.0f, 0.0f,
        };
        std::copy(tmp, tmp + 16, quad);
      } else {
        float ypos = baseY - bearingY;
        float tmp[16] = {
            xpos,     ypos,     0.0f, 0.0f,
            xpos + w, ypos,     1.0f, 0.0f,
            xpos,     ypos + h, 0.0f, 1.0f,
            xpos + w, ypos + h, 1.0f, 1.0f,
        };
        std::copy(tmp, tmp + 16, quad);
      }
      glBindTexture(GL_TEXTURE_2D, texId);
      glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(quad), quad);
      glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
      glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    curX += static_cast<float>(g.advance);
  }
  glBindVertexArray(0);
}

void UiRenderer::DrawTextEx(const std::string& utf8, float x, float y, int pxSize,
                            const ColorRGBA& colorA, const ColorRGBA& colorB, bool verticalGradient,
                            TextAlign align, FontFamily font,
                            const ColorRGBA* glowColor, float glowRadius,
                            const ColorRGBA* outerGlowColor) {
  float totalW = MeasureText(utf8, pxSize, font);
  float penX = x;
  if (align == TextAlign::Center) penX -= totalW * 0.5f;
  else if (align == TextAlign::Right) penX -= totalW;

  bool hasGrad = (colorA.r != colorB.r || colorA.g != colorB.g || colorA.b != colorB.b || colorA.a != colorB.a);
  float gradMinX = penX;
  float gradMaxX = penX + std::max(1.0f, totalW);
  float gradMinY = y - static_cast<float>(pxSize) * 0.78f;
  float gradMaxY = y + static_cast<float>(pxSize) * 0.06f;

  if ((glowColor && glowColor->a > 0.01f) || (outerGlowColor && outerGlowColor->a > 0.01f)) {
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    if (outerGlowColor && outerGlowColor->a > 0.01f) {
      ColorRGBA gOut = *outerGlowColor;
      gOut.a *= 0.65f;
      DrawTextCore(utf8, penX, y, pxSize, font, gOut, gOut, false, false,
                   gradMinX, gradMaxX, gradMinY, gradMaxY, 0, 1, 0, false,
                   true, std::max(4.5f, glowRadius * 0.65f));
    }
    if (glowColor && glowColor->a > 0.01f) {
      ColorRGBA gIn = *glowColor;
      gIn.a *= 0.85f;
      DrawTextCore(utf8, penX, y, pxSize, font, gIn, gIn, false, false,
                   gradMinX, gradMaxX, gradMinY, gradMaxY, 0, 1, 0, false,
                   true, std::max(0.0f, glowRadius * 0.16f));
    }
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  }

  DrawTextCore(utf8, penX, y, pxSize, font, colorA, colorB,
               hasGrad && verticalGradient, hasGrad && !verticalGradient,
               gradMinX, gradMaxX, gradMinY, gradMaxY, 0, 1, 0, false, false, 0.0f);
}

void UiRenderer::DrawText(const std::string& utf8, float x, float y, int pxSize,
                          const ColorRGBA& color, TextAlign align,
                          bool bold, const ColorRGBA* glowColor,
                          bool displayFont) {
  FontFamily f = displayFont ? FontFamily::Display : (bold ? FontFamily::Bold : FontFamily::Regular);
  float radius = displayFont ? std::max(6.0f, static_cast<float>(pxSize) * 0.085f) : 4.5f;
  DrawTextEx(utf8, x, y, pxSize, color, color, false, align, f, glowColor, radius, nullptr);
}

void UiRenderer::DrawTextSweepGradient(const std::string& utf8, float x, float y, int pxSize,
                                       TextAlign align, FontFamily font,
                                       const ColorRGBA& c0, const ColorRGBA& c1, float p1,
                                       const ColorRGBA& c2, float p2,
                                       const ColorRGBA& c3, float p3,
                                       const ColorRGBA* shadowColor, float shadowOffsetY) {
  float totalW = MeasureText(utf8, pxSize, font);
  float penX = x;
  if (align == TextAlign::Center) penX -= totalW * 0.5f;
  else if (align == TextAlign::Right) penX -= totalW;

  float gradMinX = penX;
  float gradMaxX = penX + std::max(1.0f, totalW);

  if (shadowColor && shadowColor->a > 0.01f) {
    DrawTextCore(utf8, penX, y + shadowOffsetY, pxSize, font, *shadowColor, *shadowColor,
                 false, false, gradMinX, gradMaxX, 0, 1, 0, 1, 0, false, true, 2.0f);
  }

  glUseProgram(progText_);
  glUniform2f(glGetUniformLocation(progText_, "uScreen"), static_cast<float>(screenW_), static_cast<float>(screenH_));
  glUniform4f(glGetUniformLocation(progText_, "uColorA"), c0.r, c0.g, c0.b, c0.a);
  glUniform4f(glGetUniformLocation(progText_, "uColorB"), c1.r, c1.g, c1.b, c1.a);
  glUniform4f(glGetUniformLocation(progText_, "uColor2"), c2.r, c2.g, c2.b, c2.a);
  glUniform4f(glGetUniformLocation(progText_, "uColor3"), c3.r, c3.g, c3.b, c3.a);
  glUniform4f(glGetUniformLocation(progText_, "uSweepStops"), 0.0f, p1, p2, p3);
  glUniform1i(glGetUniformLocation(progText_, "uGradMode"), 3);
  glUniform4f(glGetUniformLocation(progText_, "uGradBounds"), gradMinX, gradMaxX, 0.0f, 1.0f);
  glUniform1f(glGetUniformLocation(progText_, "uMirrorOriginY"), 0.0f);
  glUniform1f(glGetUniformLocation(progText_, "uMirrorFadeH"), 0.0f);
  glActiveTexture(GL_TEXTURE0);
  glUniform1i(glGetUniformLocation(progText_, "uGlyph"), 0);
  glBindVertexArray(vao_);
  glBindBuffer(GL_ARRAY_BUFFER, vbo_);

  float curX = penX;
  size_t i = 0;
  while (i < utf8.size()) {
    uint32_t cp = NextUtf8(utf8, i);
    const Glyph& g = GetGlyph(cp, pxSize, font);
    if (g.tex && g.w > 0 && g.h > 0) {
      float xpos = curX + static_cast<float>(g.bearingX);
      float ypos = y - static_cast<float>(g.bearingY);
      float w = static_cast<float>(g.w);
      float h = static_cast<float>(g.h);
      float quad[16] = {
          xpos,     ypos,     0.0f, 0.0f,
          xpos + w, ypos,     1.0f, 0.0f,
          xpos,     ypos + h, 0.0f, 1.0f,
          xpos + w, ypos + h, 1.0f, 1.0f,
      };
      glBindTexture(GL_TEXTURE_2D, g.tex);
      glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(quad), quad);
      glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
      glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    curX += static_cast<float>(g.advance);
  }
  glBindVertexArray(0);
}

void UiRenderer::DrawTextReflected(const std::string& utf8, float x, float topY, int pxSize,
                                   const ColorRGBA& color, TextAlign align, FontFamily font,
                                   float scaleY, float maxAlpha,
                                   const ColorRGBA* glowColor) {
  float totalW = MeasureText(utf8, pxSize, font);
  float penX = x;
  if (align == TextAlign::Center) penX -= totalW * 0.5f;
  else if (align == TextAlign::Right) penX -= totalW;

  float fadeH = static_cast<float>(pxSize) * scaleY * 0.88f;
  if (glowColor && glowColor->a > 0.01f) {
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    ColorRGBA g = *glowColor;
    g.a = maxAlpha * 0.42f;
    DrawTextCore(utf8, penX, topY, pxSize, font, g, g, false, false, 0, 1, 0, 1,
                 topY, scaleY, fadeH, true, true, 1.5f);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  }
  ColorRGBA mainC = color;
  mainC.a = maxAlpha;
  DrawTextCore(utf8, penX, topY, pxSize, font, mainC, mainC, false, false, 0, 1, 0, 1,
               topY, scaleY, fadeH, true, true, 0.0f);
}

void UiRenderer::DrawCircularText(const std::string& utf8, float cx, float cy, float radius,
                                  float centerAngleRad, int pxSize, const ColorRGBA& color,
                                  FontFamily font, float letterSpacingPx,
                                  const ColorRGBA* glowColor) {
  std::vector<uint32_t> cps;
  std::vector<float> advs;
  float totalArc = 0.0f;
  size_t i = 0;
  while (i < utf8.size()) {
    uint32_t cp = NextUtf8(utf8, i);
    const Glyph& g = GetGlyph(cp, pxSize, font);
    float a = static_cast<float>(g.advance) + letterSpacingPx;
    cps.push_back(cp);
    advs.push_back(a);
    totalArc += a;
  }
  if (cps.empty() || radius < 10.0f) return;

  float curArc = -totalArc * 0.5f;
  glUseProgram(progText_);
  glUniform2f(glGetUniformLocation(progText_, "uScreen"), static_cast<float>(screenW_), static_cast<float>(screenH_));
  glUniform1i(glGetUniformLocation(progText_, "uGradMode"), 0);
  glUniform1f(glGetUniformLocation(progText_, "uMirrorFadeH"), 0.0f);
  glActiveTexture(GL_TEXTURE0);
  glUniform1i(glGetUniformLocation(progText_, "uGlyph"), 0);

  for (size_t idx = 0; idx < cps.size(); ++idx) {
    const Glyph& g = GetGlyph(cps[idx], pxSize, font);
    float midArc = curArc + advs[idx] * 0.5f;
    float theta = centerAngleRad + midArc / radius;
    curArc += advs[idx];

    if (!g.tex || g.w <= 0 || g.h <= 0) continue;
    float cosT = std::cos(theta);
    float sinT = std::sin(theta);
    float tx = -sinT, ty = cosT;
    float ux = -cosT, uy = -sinT;

    float gx = cx + cosT * (radius + static_cast<float>(pxSize) * 0.35f);
    float gy = cy + sinT * (radius + static_cast<float>(pxSize) * 0.35f);

    auto drawRot = [&](GLuint texId, float wPx, float hPx, float bxOff, float byOff, const ColorRGBA& c) {
      glUniform4f(glGetUniformLocation(progText_, "uColorA"), c.r, c.g, c.b, c.a);
      glUniform4f(glGetUniformLocation(progText_, "uColorB"), c.r, c.g, c.b, c.a);
      float hw = wPx * 0.5f;
      float topOff = -byOff;
      float botOff = topOff + hPx;
      float x0 = gx + tx * (-hw) + ux * topOff;
      float y0 = gy + ty * (-hw) + uy * topOff;
      float x1 = gx + tx * (+hw) + ux * topOff;
      float y1 = gy + ty * (+hw) + uy * topOff;
      float x2 = gx + tx * (-hw) + ux * botOff;
      float y2 = gy + ty * (-hw) + uy * botOff;
      float x3 = gx + tx * (+hw) + ux * botOff;
      float y3 = gy + ty * (+hw) + uy * botOff;
      (void)bxOff;
      float quad[16] = {
          x0, y0, 0.0f, 0.0f,
          x1, y1, 1.0f, 0.0f,
          x2, y2, 0.0f, 1.0f,
          x3, y3, 1.0f, 1.0f,
      };
      glBindVertexArray(vao_);
      glBindBuffer(GL_ARRAY_BUFFER, vbo_);
      glBindTexture(GL_TEXTURE_2D, texId);
      glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(quad), quad);
      glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
      glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    };

    if (glowColor && glowColor->a > 0.01f && g.glowTex) {
      glBlendFunc(GL_SRC_ALPHA, GL_ONE);
      ColorRGBA gc = *glowColor;
      gc.a *= 0.72f;
      drawRot(g.glowTex, static_cast<float>(g.glowW) + 2.0f, static_cast<float>(g.glowH) + 2.0f,
              static_cast<float>(g.bearingX), static_cast<float>(g.bearingY + g.glowPad) + 1.0f, gc);
      glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }
    drawRot(g.tex, static_cast<float>(g.w), static_cast<float>(g.h),
            static_cast<float>(g.bearingX), static_cast<float>(g.bearingY), color);
  }
  glBindVertexArray(0);
}

void UiRenderer::SetClip(float x, float y, float w, float h) {
  glEnable(GL_SCISSOR_TEST);
  int sx = std::max(0, static_cast<int>(x));
  int sy = std::max(0, screenH_ - static_cast<int>(y + h));
  glScissor(sx, sy, std::max(1, static_cast<int>(w)), std::max(1, static_cast<int>(h)));
}

void UiRenderer::ClearClip() { glDisable(GL_SCISSOR_TEST); }

void UiRenderer::DrawCrtOverlay(float timeSec) {
  if (!progCrt_) return;
  static const float kUnitQuad[8] = {0.f, 0.f, 1.f, 0.f, 0.f, 1.f, 1.f, 1.f};
  glDisable(GL_SCISSOR_TEST);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glUseProgram(progCrt_);
  glUniform2f(glGetUniformLocation(progCrt_, "uResolution"),
              static_cast<float>(screenW_), static_cast<float>(screenH_));
  glUniform1f(glGetUniformLocation(progCrt_, "uTime"), timeSec);
  glBindVertexArray(vao_);
  glBindBuffer(GL_ARRAY_BUFFER, vbo_);
  glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(kUnitQuad), kUnitQuad);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  glBindVertexArray(0);
}

} // namespace neon85
