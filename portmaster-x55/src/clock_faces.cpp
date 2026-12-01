#include "clock_faces.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace neon85 {

namespace {

constexpr float kPi = 3.14159265359f;

const char* kVnWeekdays[7] = {
    "Chủ Nhật", "Thứ Hai", "Thứ Ba", "Thứ Tư", "Thứ Năm", "Thứ Sáu", "Thứ Bảy"
};

const char* kVnWeekdaysUpper[7] = {
    "CHỦ NHẬT", "THỨ HAI", "THỨ BA", "THỨ TƯ", "THỨ NĂM", "THỨ SÁU", "THỨ BẢY"
};

const char* kShortWeekdays[7] = {"CN", "T2", "T3", "T4", "T5", "T6", "T7"};

ColorRGBA Rgba(const ColorRGB& c, float a = 1.0f) { return {c.r, c.g, c.b, a}; }

ColorRGB LerpRgb(const ColorRGB& a, const ColorRGB& b, float t) {
  return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

constexpr ColorRGB HexRgb(uint32_t hex) {
  return {
      static_cast<float>((hex >> 16) & 0xFF) / 255.0f,
      static_cast<float>((hex >> 8) & 0xFF) / 255.0f,
      static_cast<float>(hex & 0xFF) / 255.0f,
  };
}

size_t CountUtf8Codepoints(const std::string& s) {
  size_t cnt = 0;
  for (unsigned char c : s) {
    if ((c & 0xC0) != 0x80) ++cnt;
  }
  return cnt;
}

// ----------------------------------------------------------------------------
// 1. Exact 45-degree mitered 7-segment polygon coordinates (100 x 106 box)
// ----------------------------------------------------------------------------
const bool kSevenSegMap[11][7] = {
    {true, true, true, true, true, true, false},     // 0
    {false, true, true, false, false, false, false}, // 1
    {true, true, false, true, true, false, true},    // 2
    {true, true, true, true, false, false, true},    // 3
    {false, true, true, false, false, true, true},   // 4
    {true, false, true, true, false, true, true},    // 5
    {true, false, true, true, true, true, true},     // 6
    {true, true, true, false, false, false, false},  // 7
    {true, true, true, true, true, true, true},      // 8
    {true, true, true, true, false, true, true},     // 9
    {false, false, false, false, false, false, true} // '-' (10)
};

const float kSegPolys[7][6][2] = {
    {{11.5f, 10.75f}, {19.25f, 3.0f}, {80.75f, 3.0f}, {88.5f, 10.75f}, {80.75f, 18.5f}, {19.25f, 18.5f}},     // a
    {{89.25f, 13.5f}, {97.0f, 21.25f}, {97.0f, 42.75f}, {89.25f, 50.5f}, {81.5f, 42.75f}, {81.5f, 21.25f}},   // b
    {{89.25f, 55.5f}, {97.0f, 63.25f}, {97.0f, 84.75f}, {89.25f, 92.5f}, {81.5f, 84.75f}, {81.5f, 63.25f}},   // c
    {{11.5f, 95.25f}, {19.25f, 87.5f}, {80.75f, 87.5f}, {88.5f, 95.25f}, {80.75f, 103.0f}, {19.25f, 103.0f}}, // d
    {{10.75f, 55.5f}, {18.5f, 63.25f}, {18.5f, 84.75f}, {10.75f, 92.5f}, {3.0f, 84.75f}, {3.0f, 63.25f}},     // e
    {{10.75f, 13.5f}, {18.5f, 21.25f}, {18.5f, 42.75f}, {10.75f, 50.5f}, {3.0f, 42.75f}, {3.0f, 21.25f}},     // f
    {{11.75f, 53.0f}, {19.5f, 45.25f}, {80.5f, 45.25f}, {88.25f, 53.0f}, {80.5f, 60.75f}, {19.5f, 60.75f}},   // g
};

void DrawSevenSegChar(UiRenderer& ui, char ch, float x, float y, float w, float h,
                      const ColorRGB& col, bool ecoMode, bool drawGhost = true,
                      bool mirroredVertFade = false, float alphaScale = 1.0f) {
  int idx = -1;
  if (ch >= '0' && ch <= '9') idx = ch - '0';
  else if (ch == '-') idx = 10;
  if (idx < 0) return;

  float sx = w / 100.0f;
  float sy = h / 106.0f;

  // Draw unlit ghost segments first (0.09 alpha)
  if (drawGhost && !mirroredVertFade) {
    for (int s = 0; s < 7; ++s) {
      if (kSevenSegMap[idx][s]) continue;
      Vec2 pts[6];
      for (int p = 0; p < 6; ++p) {
        pts[p] = {x + kSegPolys[s][p][0] * sx, y + kSegPolys[s][p][1] * sy};
      }
      ui.DrawPolygonSdf(pts, 6, Rgba(col, 0.09f * alphaScale), 0.0f, false);
    }
  }

  // Draw lit segments with smooth analytic Gaussian SDF bloom + crisp core
  for (int s = 0; s < 7; ++s) {
    if (!kSevenSegMap[idx][s]) continue;
    Vec2 pts[6];
    for (int p = 0; p < 6; ++p) {
      float px = kSegPolys[s][p][0] * sx;
      float py = kSegPolys[s][p][1] * sy;
      if (mirroredVertFade) py = h - py;
      pts[p] = {x + px, y + py};
    }

    if (mirroredVertFade) {
      ui.DrawPolygonSdf(pts, 6, Rgba(col, 0.44f * alphaScale),
                        ecoMode ? 1.0f : 2.0f, false, y, h);
    } else {
      if (!ecoMode) {
        ui.DrawPolygonSdf(pts, 6, Rgba(col, 0.52f * alphaScale),
                          (w > 60.f ? 5.6f : 2.2f), true);
        ui.DrawPolygonSdf(pts, 6, Rgba(col, 0.64f * alphaScale),
                          (w > 60.f ? 1.9f : 0.9f), true);
      }
      ui.DrawPolygonSdf(pts, 6, Rgba(col, 0.98f * alphaScale), 0.0f, false);
    }
  }
}

// ----------------------------------------------------------------------------
// 2. Falling Multi-Color Luminous Light Bars (21 parallel bars per digit!)
// ----------------------------------------------------------------------------
struct LightBarSpec {
  int segIdx;
  int subIdx;
  float left, top, width, height; // fraction 0..1 of digit box
  bool horiz;
};

const LightBarSpec kFallingBars[21] = {
    {0, 0, 0.16f, 0.020f, 0.68f, 0.036f, true},
    {0, 1, 0.19f, 0.066f, 0.62f, 0.036f, true},
    {0, 2, 0.22f, 0.112f, 0.56f, 0.032f, true},

    {1, 0, 0.89f, 0.10f, 0.052f, 0.36f, false},
    {1, 1, 0.82f, 0.13f, 0.052f, 0.33f, false},
    {1, 2, 0.75f, 0.16f, 0.046f, 0.29f, false},

    {2, 0, 0.89f, 0.54f, 0.052f, 0.36f, false},
    {2, 1, 0.82f, 0.54f, 0.052f, 0.33f, false},
    {2, 2, 0.75f, 0.55f, 0.046f, 0.29f, false},

    {3, 0, 0.22f, 0.856f, 0.56f, 0.032f, true},
    {3, 1, 0.19f, 0.898f, 0.62f, 0.036f, true},
    {3, 2, 0.16f, 0.944f, 0.68f, 0.036f, true},

    {4, 0, 0.058f, 0.54f, 0.052f, 0.36f, false},
    {4, 1, 0.128f, 0.54f, 0.052f, 0.33f, false},
    {4, 2, 0.198f, 0.55f, 0.046f, 0.29f, false},

    {5, 0, 0.058f, 0.10f, 0.052f, 0.36f, false},
    {5, 1, 0.128f, 0.13f, 0.052f, 0.33f, false},
    {5, 2, 0.198f, 0.16f, 0.046f, 0.29f, false},

    {6, 0, 0.20f, 0.445f, 0.60f, 0.032f, true},
    {6, 1, 0.17f, 0.484f, 0.66f, 0.036f, true},
    {6, 2, 0.20f, 0.526f, 0.60f, 0.032f, true},
};

const ColorRGB kExtraBarPalette[8] = {
    HexRgb(0x38bdf8), HexRgb(0x818cf8), HexRgb(0xf472b6), HexRgb(0xfb923c),
    HexRgb(0x34d399), HexRgb(0xa855f7), HexRgb(0xfacc15), HexRgb(0x22d3ee),
};

void DrawFallingBarsDigit(UiRenderer& ui, char ch, int slotOffset, float animProg,
                          float dx, float dy, float dw, float dh,
                          const ColorRGB& pCol, const ColorRGB& sCol, const ColorRGB& aCol,
                          bool ecoMode) {
  int dIdx = std::clamp(ch - '0', 0, 9);
  ColorRGB pool[11] = {
      pCol, aCol, sCol,
      kExtraBarPalette[0], kExtraBarPalette[1], kExtraBarPalette[2], kExtraBarPalette[3],
      kExtraBarPalette[4], kExtraBarPalette[5], kExtraBarPalette[6], kExtraBarPalette[7],
  };

  int litIdx = 0;
  for (int b = 0; b < 21; ++b) {
    const auto& bar = kFallingBars[b];
    if (!kSevenSegMap[dIdx][bar.segIdx]) continue;

    ColorRGB c1 = pool[(litIdx + slotOffset * 2 + bar.subIdx) % 11];
    ColorRGB c2 = pool[(litIdx + slotOffset * 2 + bar.subIdx + 3) % 11];

    float delay = ecoMode ? 0.0f : static_cast<float>(litIdx % 7) * 0.055f + static_cast<float>(bar.subIdx) * 0.035f;
    float p = std::clamp((animProg - delay) / std::max(0.15f, 1.0f - delay), 0.0f, 1.0f);
    // Cubic ease-out drop
    float ease = 1.0f - std::pow(1.0f - p, 3.0f);
    float fallDist = 90.0f + static_cast<float>((litIdx * 19) % 75);
    float yOff = ecoMode ? 0.0f : ((1.0f - ease) * -fallDist);
    float alpha = ecoMode ? 1.0f : (0.12f + 0.84f * ease);

    float bx = dx + bar.left * dw;
    float by = dy + bar.top * dh + yOff;
    float bw = bar.width * dw;
    float bh = bar.height * dh;
    float rad = std::min(bw, bh) * 0.5f;

    if (!ecoMode) {
      ColorRGB mid = LerpRgb(c1, c2, 0.5f);
      ui.DrawRoundedRectGlow(bx, by, bw, bh, rad, Rgba(mid, 0.48f * alpha), 9.0f, true);
    }
    ui.DrawRoundedRectGradient(bx, by, bw, bh, rad,
                               Rgba(c1, 0.96f * alpha), Rgba(c2, 0.96f * alpha),
                               !bar.horiz, {0, 0, 0, 0}, 0.0f);
    litIdx++;
  }
}

// ----------------------------------------------------------------------------
// 3. Matrix 5x7 LED Font
// ----------------------------------------------------------------------------
const uint8_t kMatrixFont[10][7] = {
    {0b01110, 0b10001, 0b10011, 0b10101, 0b11001, 0b10001, 0b01110}, // 0
    {0b00100, 0b01100, 0b00100, 0b00100, 0b00100, 0b00100, 0b01110}, // 1
    {0b01110, 0b10001, 0b00001, 0b00110, 0b01000, 0b10000, 0b11111}, // 2
    {0b11110, 0b00001, 0b00001, 0b01110, 0b00001, 0b00001, 0b11110}, // 3
    {0b00010, 0b00110, 0b01010, 0b10010, 0b11111, 0b00010, 0b00010}, // 4
    {0b11111, 0b10000, 0b11110, 0b00001, 0b00001, 0b10001, 0b01110}, // 5
    {0b01110, 0b10000, 0b11110, 0b00001, 0b00001, 0b10001, 0b01110}, // 6
    {0b11111, 0b00001, 0b00010, 0b00100, 0b01000, 0b01000, 0b01000}, // 7
    {0b01110, 0b10001, 0b10001, 0b01110, 0b10001, 0b10001, 0b01110}, // 8
    {0b01110, 0b10001, 0b10001, 0b01111, 0b00001, 0b00001, 0b01110}, // 9
};

} // namespace

std::string FormatVietnameseDate(const std::tm& tmNow) {
  char buf[128];
  std::snprintf(buf, sizeof(buf), "%s, %02d Tháng %02d, %04d",
                kVnWeekdays[std::clamp(tmNow.tm_wday, 0, 6)],
                tmNow.tm_mday, tmNow.tm_mon + 1, tmNow.tm_year + 1900);
  return std::string(buf);
}

void ClockFacesRenderer::Render(UiRenderer& ui, const std::tm& tmNow, float timeSec, float dt,
                                ClockStyle style, bool is24Hour, bool showSeconds,
                                bool ecoMode, const PaletteTheme& theme) {
  if (tmNow.tm_sec != lastSecObserved_) {
    lastSecObserved_ = tmNow.tm_sec;
    smoothSecFrac_ = 0.0f;
  } else {
    smoothSecFrac_ = std::min(0.999f, smoothSecFrac_ + std::max(0.0f, dt));
  }

  int h24 = tmNow.tm_hour;
  int hDisp = is24Hour ? h24 : (h24 % 12 == 0 ? 12 : h24 % 12);
  const char* period = (h24 >= 12) ? "PM" : "AM";
  int wday = std::clamp(tmNow.tm_wday, 0, 6);

  char hh[4], mm[4], ss[4], dd[4], mo[4], yyyy[8];
  std::snprintf(hh, sizeof(hh), "%02d", hDisp);
  std::snprintf(mm, sizeof(mm), "%02d", tmNow.tm_min);
  std::snprintf(ss, sizeof(ss), "%02d", tmNow.tm_sec);
  std::snprintf(dd, sizeof(dd), "%02d", tmNow.tm_mday);
  std::snprintf(mo, sizeof(mo), "%02d", tmNow.tm_mon + 1);
  std::snprintf(yyyy, sizeof(yyyy), "%04d", tmNow.tm_year + 1900);

  // Track individual digit drops for FallingBars
  char cur6[6] = {hh[0], hh[1], mm[0], mm[1], ss[0], ss[1]};
  for (int i = 0; i < 6; ++i) {
    if (cur6[i] != lastDigits_[i]) {
      lastDigits_[i] = cur6[i];
      digitDropAnim_[i] = 0.0f;
    } else {
      digitDropAnim_[i] = std::min(1.0f, digitDropAnim_[i] + dt * 2.2f);
    }
  }

  // Track card flips for Flip clock
  std::string curPairs[3] = {hh, mm, ss};
  for (int i = 0; i < 3; ++i) {
    if (curPairs[i] != flipCurr_[i]) {
      flipPrev_[i] = flipCurr_[i];
      flipCurr_[i] = curPairs[i];
      flipAnim_[i] = 0.0f;
    } else {
      flipAnim_[i] = std::min(1.0f, flipAnim_[i] + dt / 0.45f);
    }
  }

  std::string dateStr = FormatVietnameseDate(tmNow);
  ColorRGBA glowPrimary = Rgba(theme.primary, ecoMode ? 0.25f : 0.85f);
  ColorRGBA glowSecondary = Rgba(theme.secondary, ecoMode ? 0.20f : 0.75f);
  ColorRGBA glowAccent = Rgba(theme.accent, ecoMode ? 0.20f : 0.82f);
  ColorRGBA white{1.f, 1.f, 1.f, 1.f};
  bool colonLit = ecoMode || (tmNow.tm_sec % 2 == 0);

  // ==========================================================================
  // 1. ANALOG (Kim Retro — 3-stop gradient rim + outer glow + 60 ticks + numerals + Day-Date box + NO bottom text)
  // ==========================================================================
  if (style == ClockStyle::Analog) {
    float cx = 640.f, cy = 330.f, r = 208.f;
    if (!ecoMode) {
      ui.DrawRadialGlow(cx, cy, r * 1.38f, Rgba(theme.primary, 0.28f), true, 2.2f);
    }

    // Dark dial face + inner ring
    ui.DrawCircle(cx, cy, r, {0.02f, 0.043f, 0.145f, 0.94f}, {0, 0, 0, 0}, 0.f);
    ui.DrawCircle(cx, cy, r * 0.924f, {0.03f, 0.06f, 0.20f, 0.50f}, Rgba(theme.secondary, 0.22f), 1.1f);

    // 3-stop gradient rim matching ClockFaces.tsx linearGradient #rimGrad
    ColorRGBA rimB = Rgba(theme.secondary, 1.0f);
    ColorRGBA rimC = Rgba(theme.accent, 1.0f);
    ColorRGBA rimGlow = Rgba(theme.primary, 0.55f);
    ui.DrawArc(cx, cy, r, ecoMode ? 2.5f : 4.2f, 0.0f, 2.0f * kPi,
               Rgba(theme.primary, 1.0f), false,
               ecoMode ? nullptr : &rimGlow, 14.0f, &rimB, &rimC);

    // 60 tick marks
    for (int i = 0; i < 60; ++i) {
      bool isHr = (i % 5 == 0);
      float ang = (static_cast<float>(i) * 6.0f * kPi / 180.0f) - kPi * 0.5f;
      float rOut = r * 0.911f;
      float rIn = isHr ? r * 0.791f : r * 0.861f;
      ColorRGBA tc = isHr ? Rgba(theme.primary, 0.95f) : Rgba(theme.accent, 0.38f);
      ui.DrawLine(cx + std::cos(ang) * rIn, cy + std::sin(ang) * rIn,
                  cx + std::cos(ang) * rOut, cy + std::sin(ang) * rOut,
                  isHr ? 3.8f : 1.5f, tc, (isHr && !ecoMode) ? &glowPrimary : nullptr, 6.5f);
    }

    // 12, 3, 6, 9 Numerals
    ui.DrawTextEx("12", cx, cy - r * 0.39f + 7.f, 22, {0.89f, 0.91f, 0.94f, 0.88f}, {0.89f, 0.91f, 0.94f, 0.88f},
                  false, TextAlign::Center, FontFamily::Display, nullptr);
    ui.DrawTextEx("3", cx + r * 0.418f, cy + 8.f, 22, {0.89f, 0.91f, 0.94f, 0.88f}, {0.89f, 0.91f, 0.94f, 0.88f},
                  false, TextAlign::Center, FontFamily::Display, nullptr);
    ui.DrawTextEx("6", cx, cy + r * 0.468f, 22, {0.89f, 0.91f, 0.94f, 0.88f}, {0.89f, 0.91f, 0.94f, 0.88f},
                  false, TextAlign::Center, FontFamily::Display, nullptr);
    ui.DrawTextEx("9", cx - r * 0.418f, cy + 8.f, 22, {0.89f, 0.91f, 0.94f, 0.88f}, {0.89f, 0.91f, 0.94f, 0.88f},
                  false, TextAlign::Center, FontFamily::Display, nullptr);

    // Top Digital Sub-Time
    char subTime[24];
    std::snprintf(subTime, sizeof(subTime), "%s:%s%s%s", hh, mm, is24Hour ? "" : " ", is24Hour ? "" : period);
    ui.DrawTextEx(subTime, cx, cy - r * 0.228f, 17, Rgba(theme.accent, 0.96f), Rgba(theme.accent, 0.96f),
                  false, TextAlign::Center, FontFamily::Display, ecoMode ? nullptr : &glowAccent, 5.f);

    // Recessed Day-Date Complication Box
    float boxW = 166.f, boxH = 34.f;
    float bx = cx - boxW * 0.5f, by = cy + r * 0.24f - boxH * 0.5f;
    ui.DrawRoundedRect(bx, by, boxW, boxH, 7.f, {0.012f, 0.027f, 0.110f, 0.96f}, Rgba(theme.primary, 0.55f), 1.3f);
    ui.DrawLine(bx + 54.f, by + 2.f, bx + 54.f, by + boxH - 2.f, 1.0f, Rgba(theme.primary, 0.30f));
    ui.DrawTextEx(kShortWeekdays[wday], bx + 27.f, by + 22.f, 14, Rgba(theme.primary, 0.98f), Rgba(theme.primary, 0.98f),
                  false, TextAlign::Center, FontFamily::Display);
    char fullD[20];
    std::snprintf(fullD, sizeof(fullD), "%s-%s-%s", dd, mo, yyyy);
    ui.DrawTextEx(fullD, bx + 110.f, by + 22.f, 14, {0.97f, 0.98f, 0.99f, 0.96f}, {0.97f, 0.98f, 0.99f, 0.96f},
                  false, TextAlign::Center, FontFamily::Display);

    // Double-layered hands + smooth fractional second
    float sec = static_cast<float>(tmNow.tm_sec) + smoothSecFrac_;
    float min = static_cast<float>(tmNow.tm_min) + sec / 60.0f;
    float hr = static_cast<float>(h24 % 12) + min / 60.0f;

    float hrAng = (hr / 12.0f) * 2.0f * kPi - kPi * 0.5f;
    float minAng = (min / 60.0f) * 2.0f * kPi - kPi * 0.5f;
    float secAng = (sec / 60.0f) * 2.0f * kPi - kPi * 0.5f;

    ui.DrawLine(cx - std::cos(hrAng) * 22.f, cy - std::sin(hrAng) * 22.f,
                cx + std::cos(hrAng) * r * 0.50f, cy + std::sin(hrAng) * r * 0.50f,
                9.2f, Rgba(theme.primary, 0.98f), ecoMode ? nullptr : &glowPrimary, 14.f);
    ui.DrawLine(cx - std::cos(hrAng) * 16.f, cy - std::sin(hrAng) * 16.f,
                cx + std::cos(hrAng) * r * 0.47f, cy + std::sin(hrAng) * r * 0.47f,
                3.0f, white);

    ui.DrawLine(cx - std::cos(minAng) * 26.f, cy - std::sin(minAng) * 26.f,
                cx + std::cos(minAng) * r * 0.72f, cy + std::sin(minAng) * r * 0.72f,
                6.5f, Rgba(theme.secondary, 0.98f), ecoMode ? nullptr : &glowSecondary, 11.f);
    ui.DrawLine(cx - std::cos(minAng) * 20.f, cy - std::sin(minAng) * 20.f,
                cx + std::cos(minAng) * r * 0.69f, cy + std::sin(minAng) * r * 0.69f,
                2.4f, white);

    if (showSeconds) {
      ui.DrawLine(cx - std::cos(secAng) * 38.f, cy - std::sin(secAng) * 38.f,
                  cx + std::cos(secAng) * r * 0.82f, cy + std::sin(secAng) * r * 0.82f,
                  2.8f, Rgba(theme.accent, 0.98f), ecoMode ? nullptr : &glowAccent, 8.f);
    }
    ui.DrawCircle(cx, cy, 8.8f, white, Rgba(theme.primary, 0.98f), 3.6f);
    return;
  }

  // ==========================================================================
  // 2. SEGMENT (Thanh Tinh Thể LCD — 45°-mitered SDF segments + Gaussian bloom + mirrored reflection)
  // ==========================================================================
  if (style == ClockStyle::Segment) {
    float dw = 108.f, dh = 148.f, dg = 18.f;
    float sdw = 56.f, sdh = 78.f;
    float totalW = (dw * 4 + dg * 2 + 46.f) + (showSeconds ? (24.f + sdw * 2 + 10.f) : 0.f);
    float sx = 640.f - totalW * 0.5f;
    float topY = 178.f;

    DrawSevenSegChar(ui, hh[0], sx, topY, dw, dh, theme.primary, ecoMode);
    DrawSevenSegChar(ui, hh[1], sx + dw + dg, topY, dw, dh, theme.primary, ecoMode);

    float colonX = sx + dw * 2 + dg + 14.f;
    float cAlpha = colonLit ? 1.0f : 0.16f;
    if (colonLit && !ecoMode) {
      ui.DrawRoundedRectGlow(colonX, topY + 38.f, 16.f, 16.f, 3.f, Rgba(theme.accent, 0.48f), 10.f, true);
      ui.DrawRoundedRectGlow(colonX, topY + 94.f, 16.f, 16.f, 3.f, Rgba(theme.accent, 0.48f), 10.f, true);
    }
    ui.DrawRoundedRect(colonX, topY + 38.f, 16.f, 16.f, 3.f, Rgba(theme.accent, cAlpha), {0, 0, 0, 0}, 0.f);
    ui.DrawRoundedRect(colonX, topY + 94.f, 16.f, 16.f, 3.f, Rgba(theme.accent, cAlpha), {0, 0, 0, 0}, 0.f);

    float mX = colonX + 32.f;
    DrawSevenSegChar(ui, mm[0], mX, topY, dw, dh, theme.primary, ecoMode);
    DrawSevenSegChar(ui, mm[1], mX + dw + dg, topY, dw, dh, theme.primary, ecoMode);

    float sX = mX + dw * 2 + dg + 24.f;
    if (showSeconds) {
      if (!is24Hour) {
        ui.DrawTextEx(period, sX, topY + 38.f, 22, Rgba(theme.secondary, 0.96f), Rgba(theme.secondary, 0.96f),
                      false, TextAlign::Left, FontFamily::Display, ecoMode ? nullptr : &glowSecondary, 6.f);
      }
      DrawSevenSegChar(ui, ss[0], sX, topY + dh - sdh, sdw, sdh, theme.accent, ecoMode);
      DrawSevenSegChar(ui, ss[1], sX + sdw + 10.f, topY + dh - sdh, sdw, sdh, theme.accent, ecoMode);
    } else if (!is24Hour) {
      ui.DrawTextEx(period, mX + dw * 2 + dg + 18.f, topY + 46.f, 26, Rgba(theme.secondary, 0.96f),
                    Rgba(theme.secondary, 0.96f), false, TextAlign::Left, FontFamily::Display,
                    ecoMode ? nullptr : &glowSecondary, 6.f);
    }

    // Mirrored VFD Floor Reflection directly below LCD digits
    float refY = topY + dh + 6.f;
    float refH = dh * 0.56f;
    DrawSevenSegChar(ui, hh[0], sx, refY, dw, refH, theme.primary, ecoMode, false, true, 1.0f);
    DrawSevenSegChar(ui, hh[1], sx + dw + dg, refY, dw, refH, theme.primary, ecoMode, false, true, 1.0f);
    ui.DrawRoundedRect(colonX, refY + 21.f, 16.f, 9.f, 2.f, Rgba(theme.accent, cAlpha * 0.30f), {0, 0, 0, 0}, 0.f);
    ui.DrawRoundedRect(colonX, refY + 52.f, 16.f, 9.f, 2.f, Rgba(theme.accent, cAlpha * 0.14f), {0, 0, 0, 0}, 0.f);
    DrawSevenSegChar(ui, mm[0], mX, refY, dw, refH, theme.primary, ecoMode, false, true, 1.0f);
    DrawSevenSegChar(ui, mm[1], mX + dw + dg, refY, dw, refH, theme.primary, ecoMode, false, true, 1.0f);
    if (showSeconds) {
      float sRefH = sdh * 0.56f;
      DrawSevenSegChar(ui, ss[0], sX, refY, sdw, sRefH, theme.accent, ecoMode, false, true, 1.0f);
      DrawSevenSegChar(ui, ss[1], sX + sdw + 10.f, refY, sdw, sRefH, theme.accent, ecoMode, false, true, 1.0f);
    }

    // Bottom Synchronized Wide-Ratio LCD Weekday + DD-MM-YYYY strip
    char lcdDate[16];
    std::snprintf(lcdDate, sizeof(lcdDate), "%s-%s-%s", dd, mo, yyyy);
    const char* dayUpper = kVnWeekdaysUpper[wday];
    float dayW = ui.MeasureText(dayUpper, 22, FontFamily::Display);
    float dStripW = 10 * 22.f + 9 * 4.f;
    float stripX = 640.f - (dayW + 22.f + dStripW) * 0.5f;
    float stripY = 478.f;

    ui.DrawTextEx(dayUpper, stripX, stripY + 23.f, 22, Rgba(theme.secondary, 0.98f), Rgba(theme.secondary, 0.98f),
                  false, TextAlign::Left, FontFamily::Display, ecoMode ? nullptr : &glowSecondary, 6.f);
    float dx = stripX + dayW + 22.f;
    for (int i = 0; lcdDate[i] != '\0'; ++i) {
      float cw = (lcdDate[i] == '-') ? 16.f : 23.f;
      DrawSevenSegChar(ui, lcdDate[i], dx, stripY + 1.f, cw, 25.f, theme.accent, ecoMode, true);
      dx += cw + 4.f;
    }
    return;
  }

  // ==========================================================================
  // 3. FLIP (Lật Lịch Cơ Khí — subtle frosted glass + Gaussian shadow/halo + 3D folding hinge)
  // ==========================================================================
  if (style == ClockStyle::Flip) {
    auto drawFlipCard = [&](float x, float y, float w, float h, int slotIdx, const char* lbl, int fontPx) {
      const std::string& curr = flipCurr_[slotIdx];
      const std::string& prev = flipPrev_[slotIdx];
      float anim = ecoMode ? 1.0f : flipAnim_[slotIdx];

      ui.DrawRoundedRectGlow(x, y, w, h, 24.f, {0.004f, 0.008f, 0.03f, 0.72f}, 22.f, false);
      if (!ecoMode) {
        ui.DrawRoundedRectGlow(x, y, w, h, 24.f, Rgba(theme.primary, 0.22f), 18.f, true);
      }
      // Outer crisp glass frame
      ui.DrawGlassRect(x, y, w, h, 24.f, {0.027f, 0.063f, 0.21f, 0.88f},
                       {0.506f, 0.549f, 0.973f, 0.35f}, 1.2f, 1, false);

      float halfH = h * 0.5f;
      float textY = y + halfH + static_cast<float>(fontPx) * 0.36f;

      // Static top half = curr
      ui.SetClip(x + 2.f, y + 2.f, w - 4.f, halfH - 3.f);
      ui.DrawRoundedRectGradient(x + 2.f, y + 2.f, w - 4.f, halfH - 2.f, 22.f,
                                 {0.055f, 0.098f, 0.302f, 0.96f}, {0.031f, 0.067f, 0.220f, 0.96f},
                                 true, {0, 0, 0, 0}, 0.f);
      ui.DrawTextEx(curr, x + w * 0.5f, textY, fontPx, white, white, false, TextAlign::Center,
                    FontFamily::Display, ecoMode ? nullptr : &glowPrimary, 8.f);
      ui.ClearClip();

      // Static bottom half = prev (while first half drops), else curr
      const std::string& botText = (anim < 0.5f) ? prev : curr;
      ui.SetClip(x + 2.f, y + halfH + 1.f, w - 4.f, halfH - 3.f);
      ui.DrawRoundedRectGradient(x + 2.f, y + halfH, w - 4.f, halfH - 2.f, 22.f,
                                 {0.020f, 0.047f, 0.173f, 0.96f}, {0.043f, 0.082f, 0.267f, 0.96f},
                                 true, {0, 0, 0, 0}, 0.f);
      ui.DrawTextEx(botText, x + w * 0.5f, textY, fontPx, white, white, false, TextAlign::Center,
                    FontFamily::Display, ecoMode ? nullptr : &glowPrimary, 8.f);
      ui.ClearClip();

      // Animated flipping leaf
      if (anim < 0.995f) {
        if (anim < 0.5f) {
          float leafScale = std::max(0.02f, std::cos((anim * 2.0f) * (kPi * 0.5f)));
          float lh = halfH * leafScale;
          ui.SetClip(x + 2.f, y + halfH - lh, w - 4.f, lh);
          ui.DrawRoundedRectGradient(x + 2.f, y + halfH - lh, w - 4.f, lh, 14.f,
                                     {0.055f, 0.10f, 0.33f, 0.98f}, {0.025f, 0.05f, 0.18f, 0.98f},
                                     true, {0, 0, 0, 0}, 0.f);
          ui.DrawTextEx(prev, x + w * 0.5f, textY, fontPx, white, white, false, TextAlign::Center,
                        FontFamily::Display, &glowPrimary, 7.f);
          ui.ClearClip();
        } else {
          float leafScale = std::max(0.02f, std::sin(((anim - 0.5f) * 2.0f) * (kPi * 0.5f)));
          float lh = halfH * leafScale;
          ui.SetClip(x + 2.f, y + halfH, w - 4.f, lh);
          ui.DrawRoundedRectGradient(x + 2.f, y + halfH, w - 4.f, lh, 14.f,
                                     {0.02f, 0.047f, 0.17f, 0.98f}, {0.045f, 0.09f, 0.28f, 0.98f},
                                     true, {0, 0, 0, 0}, 0.f);
          ui.DrawTextEx(curr, x + w * 0.5f, textY, fontPx, white, white, false, TextAlign::Center,
                        FontFamily::Display, &glowPrimary, 7.f);
          ui.ClearClip();
        }
      }

      // Center hinge slit + 2 metallic hinge pins
      ui.DrawLine(x + 2.f, y + halfH, x + w - 2.f, y + halfH, 3.0f, {0.0f, 0.0f, 0.0f, 0.85f});
      ui.DrawRoundedRect(x + 8.f, y + halfH - 7.f, 6.f, 14.f, 2.f, {0.65f, 0.72f, 0.98f, 0.42f}, {0, 0, 0, 0}, 0.f);
      ui.DrawRoundedRect(x + w - 14.f, y + halfH - 7.f, 6.f, 14.f, 2.f, {0.65f, 0.72f, 0.98f, 0.42f}, {0, 0, 0, 0}, 0.f);

      if (lbl && lbl[0]) {
        ui.DrawTextEx(lbl, x + 16.f, y + 26.f, 13, Rgba(theme.secondary, 0.96f), Rgba(theme.secondary, 0.96f),
                      false, TextAlign::Left, FontFamily::Display);
      }
    };

    float cardW = 228.f, cardH = 228.f, gap = 46.f;
    float sW = 128.f, sH = 148.f;
    float totalW = showSeconds ? (cardW * 2 + sW + gap + 24.f) : (cardW * 2 + gap);
    float sx = 640.f - totalW * 0.5f;
    float cy = 196.f;

    drawFlipCard(sx, cy, cardW, cardH, 0, is24Hour ? "24H" : period, 114);

    // Glowing colon dots between Hours and Minutes
    float colX = sx + cardW + gap * 0.5f;
    if (!ecoMode) {
      ui.DrawRoundedRectGlow(colX - 8.f, cy + cardH * 0.5f - 32.f, 16.f, 16.f, 8.f, Rgba(theme.primary, 0.58f), 9.0f, true);
      ui.DrawRoundedRectGlow(colX - 8.f, cy + cardH * 0.5f + 16.f, 16.f, 16.f, 8.f, Rgba(theme.primary, 0.58f), 9.0f, true);
    }
    ui.DrawCircle(colX, cy + cardH * 0.5f - 24.f, 7.5f, Rgba(theme.primary, 0.98f), {0, 0, 0, 0}, 0.f);
    ui.DrawCircle(colX, cy + cardH * 0.5f + 24.f, 7.5f, Rgba(theme.primary, 0.98f), {0, 0, 0, 0}, 0.f);

    drawFlipCard(sx + cardW + gap, cy, cardW, cardH, 1, "", 114);
    if (showSeconds) {
      drawFlipCard(sx + cardW * 2 + gap + 24.f, cy + (cardH - sH) * 0.5f, sW, sH, 2, "SEC", 64);
    }

    // Styled footer: THỨ HAI   30 / 11 / 2026
    char dFull[32];
    std::snprintf(dFull, sizeof(dFull), "%s / %s / %s", dd, mo, yyyy);
    const char* dayUpper = kVnWeekdaysUpper[wday];
    float w1 = ui.MeasureText(dayUpper, 22, FontFamily::Bold);
    float w2 = ui.MeasureText(dFull, 26, FontFamily::Display);
    float fx = 640.f - (w1 + 20.f + w2) * 0.5f;
    ui.DrawTextEx(dayUpper, fx, 488.f, 22, Rgba(theme.primary, 0.98f), Rgba(theme.primary, 0.98f),
                  false, TextAlign::Left, FontFamily::Bold, ecoMode ? nullptr : &glowPrimary, 8.f);
    ui.DrawTextEx(dFull, fx + w1 + 20.f, 488.f, 26, white, white, false, TextAlign::Left,
                  FontFamily::Display, ecoMode ? nullptr : &glowSecondary, 9.f);
    return;
  }

  // ==========================================================================
  // 4. MATRIX (5x7 LED Dot Matrix Arcade — real radial bloom per LED + divider + glowing footer)
  // ==========================================================================
  if (style == ClockStyle::Matrix) {
    auto drawDotDigit = [&](int d, float dx, float dy, float dotR, float step, const ColorRGB& c) {
      int digit = std::clamp(d, 0, 9);
      for (int row = 0; row < 7; ++row) {
        for (int col = 0; col < 5; ++col) {
          bool lit = (kMatrixFont[digit][row] >> (4 - col)) & 1;
          float px = dx + col * step;
          float py = dy + row * step;
          if (lit) {
            if (!ecoMode) {
              ui.DrawRadialGlow(px, py, dotR * 2.5f, Rgba(c, 0.48f), true, 2.0f);
            }
            ui.DrawCircle(px, py, dotR, Rgba(c, 0.98f), {0, 0, 0, 0}, 0.f);
          } else {
            ui.DrawCircle(px, py, dotR, Rgba(c, 0.09f), {0, 0, 0, 0}, 0.f);
          }
        }
      }
    };

    float dotR = 9.0f, step = 25.0f;
    float digW = 4 * step + dotR * 2;
    float sx = showSeconds ? 242.f : 338.f;
    float dy = 216.f;

    drawDotDigit(hh[0] - '0', sx, dy, dotR, step, theme.primary);
    drawDotDigit(hh[1] - '0', sx + digW + 26.f, dy, dotR, step, theme.primary);

    float colX = sx + (digW + 26.f) * 2 + 12.f;
    float ca = colonLit ? 1.0f : 0.16f;
    if (colonLit && !ecoMode) {
      ui.DrawRadialGlow(colX, dy + step * 2.0f, 24.f, Rgba(theme.accent, 0.55f), true, 2.0f);
      ui.DrawRadialGlow(colX, dy + step * 4.2f, 24.f, Rgba(theme.accent, 0.55f), true, 2.0f);
    }
    ui.DrawCircle(colX, dy + step * 2.0f, 8.5f, Rgba(theme.accent, ca), {0, 0, 0, 0}, 0.f);
    ui.DrawCircle(colX, dy + step * 4.2f, 8.5f, Rgba(theme.accent, ca), {0, 0, 0, 0}, 0.f);

    float mX = colX + 36.f;
    drawDotDigit(mm[0] - '0', mX, dy, dotR, step, theme.primary);
    drawDotDigit(mm[1] - '0', mX + digW + 26.f, dy, dotR, step, theme.primary);

    if (showSeconds) {
      float divX = mX + (digW + 26.f) * 2 + 12.f;
      ui.DrawLine(divX, dy + 10.f, divX, dy + step * 6.0f - 10.f, 1.5f, {0.506f, 0.549f, 0.973f, 0.20f});
      float secX = divX + 22.f;
      float sDotR = 5.2f, sStep = 14.5f;
      float secY = dy + 34.f;
      drawDotDigit(ss[0] - '0', secX, secY, sDotR, sStep, theme.accent);
      drawDotDigit(ss[1] - '0', secX + 4 * sStep + 22.f, secY, sDotR, sStep, theme.accent);
    }

    float dateW = ui.MeasureText(dateStr, 22, FontFamily::Display);
    float dStartX = is24Hour ? 640.f : (640.f - 28.f);
    ui.DrawTextEx(dateStr, dStartX, 476.f, 22, Rgba(theme.primary, 0.98f), Rgba(theme.primary, 0.98f),
                  false, TextAlign::Center, FontFamily::Display, ecoMode ? nullptr : &glowPrimary, 8.f);
    if (!is24Hour) {
      ui.DrawTextEx(period, dStartX + dateW * 0.5f + 16.f, 476.f, 18, Rgba(theme.accent, 0.98f),
                    Rgba(theme.accent, 0.98f), false, TextAlign::Left, FontFamily::Display,
                    ecoMode ? nullptr : &glowAccent, 7.f);
    }
    return;
  }

  // ==========================================================================
  // 5. RADAR (Vòng Quỹ Đạo Cyber — 96-seg dashed outer + 3 glowing arcs + rotating orbiting UPPERCASE date w/ 4-pt stars)
  // ==========================================================================
  if (style == ClockStyle::Radar) {
    float cx = 640.f, cy = 330.f;
    float rOuterGuide = 210.f;
    float rSec = 177.5f;
    float rMin = 151.25f;
    float rHr  = 125.f;

    float secFrac = (static_cast<float>(tmNow.tm_sec) + smoothSecFrac_) / 60.0f;
    float minFrac = (static_cast<float>(tmNow.tm_min) + secFrac) / 60.0f;
    float hrFrac  = (static_cast<float>(h24 % 12) + minFrac) / 12.0f;

    ui.DrawDashedCircle(cx, cy, rOuterGuide, 1.3f, 96, 0.36f, Rgba(theme.primary, 0.16f));

    // Dim track rings (ClockFaces.tsx: rgba(129,140,248,0.14), strokeWidth 7 scaled 1.25 -> 8.8)
    ColorRGBA trackCol{0.506f, 0.549f, 0.973f, 0.14f};
    ui.DrawArc(cx, cy, rSec, 8.8f, 0.f, 2.f * kPi, trackCol, false);
    ui.DrawArc(cx, cy, rMin, 8.8f, 0.f, 2.f * kPi, trackCol, false);
    ui.DrawArc(cx, cy, rHr,  8.8f, 0.f, 2.f * kPi, trackCol, false);

    float startAng = -kPi * 0.5f;
    // Hour Arc
    float hrEnd = startAng + std::max(0.02f, hrFrac) * 2.f * kPi;
    ui.DrawArc(cx, cy, rHr, 9.4f, startAng, hrEnd, Rgba(theme.secondary, 0.98f), true,
               ecoMode ? nullptr : &glowSecondary, 11.f);
    // Minute Arc
    float minEnd = startAng + std::max(0.02f, minFrac) * 2.f * kPi;
    ui.DrawArc(cx, cy, rMin, 10.0f, startAng, minEnd, Rgba(theme.primary, 0.98f), true,
               ecoMode ? nullptr : &glowPrimary, 12.f);
    // Second Arc (clean rounded cap, matching ClockFaces.tsx:1098-1112)
    if (showSeconds) {
      float secEnd = startAng + std::max(0.015f, secFrac) * 2.f * kPi;
      ui.DrawArc(cx, cy, rSec, 7.5f, startAng, secEnd, Rgba(theme.accent, 0.98f), true,
                 ecoMode ? nullptr : &glowAccent, 10.f);
    }

    // Orbiting outer UPPERCASE Vietnamese date (1 full revolution every 10s)
    float orbitAng = ecoMode ? -kPi * 0.5f : (-kPi * 0.5f + std::fmod(timeSec * (2.0f * kPi / 10.0f), 2.0f * kPi));
    std::string orbitLabel = std::string(kVnWeekdaysUpper[wday]) + ", " + dd + " THÁNG " + mo + ", " + yyyy;
    float orbitRadius = rOuterGuide + 2.f;
    ui.DrawCircularText(orbitLabel, cx, cy, orbitRadius, orbitAng, 14,
                        Rgba(theme.primary, 0.96f), FontFamily::Bold, 2.2f,
                        ecoMode ? nullptr : &glowPrimary);

    // 4-point sparkle stars bracketing curved date text
    float textArcW = ui.MeasureText(orbitLabel, 14, FontFamily::Bold) +
                     static_cast<float>(CountUtf8Codepoints(orbitLabel)) * 2.2f;
    float starR = orbitRadius + 14.f * 0.35f;
    float starOffsetAng = (textArcW * 0.5f + 12.0f) / orbitRadius;
    auto drawSparkleStar = [&](float ang) {
      float scx = cx + std::cos(ang) * starR;
      float scy = cy + std::sin(ang) * starR;
      float cosA = std::cos(ang), sinA = std::sin(ang);
      float tx = -sinA, ty = cosA;
      float R = 5.6f, W = 1.6f;
      Vec2 d1[4] = {{scx + tx * R, scy + ty * R}, {scx + cosA * W, scy + sinA * W},
                    {scx - tx * R, scy - ty * R}, {scx - cosA * W, scy - sinA * W}};
      Vec2 d2[4] = {{scx + cosA * R, scy + sinA * R}, {scx + tx * W, scy + ty * W},
                    {scx - cosA * R, scy - sinA * R}, {scx - tx * W, scy - ty * W}};
      ColorRGBA scCol = Rgba(theme.primary, 0.98f);
      float gSig = ecoMode ? 0.0f : 2.6f;
      ui.DrawPolygonSdf(d1, 4, scCol, gSig, !ecoMode);
      ui.DrawPolygonSdf(d2, 4, scCol, gSig, !ecoMode);
    };
    drawSparkleStar(orbitAng - starOffsetAng);
    drawSparkleStar(orbitAng + starOffsetAng);

    // Accent satellite dot opposite orbiting date
    float satAng = orbitAng + kPi;
    float sx = cx + std::cos(satAng) * orbitRadius;
    float sy = cy + std::sin(satAng) * orbitRadius;
    if (!ecoMode) ui.DrawRadialGlow(sx, sy, 14.f, Rgba(theme.accent, 0.72f), true, 1.8f);
    ui.DrawCircle(sx, sy, 4.0f, Rgba(theme.accent, 1.0f), {0, 0, 0, 0}, 0.f);

    // Centered Numerals
    if (!is24Hour) {
      ui.DrawTextEx(period, cx, cy - 54.f, 16, Rgba(theme.primary, 0.96f), Rgba(theme.primary, 0.96f),
                    false, TextAlign::Center, FontFamily::Display);
    }
    char hm[12];
    std::snprintf(hm, sizeof(hm), "%s:%s", hh, mm);
    ui.DrawTextEx(hm, cx, cy + 16.f, 66, white, white, false, TextAlign::Center,
                  FontFamily::Display, ecoMode ? nullptr : &glowPrimary, 10.f);
    if (showSeconds) {
      ui.DrawTextEx(ss, cx, cy + 62.f, 28, Rgba(theme.accent, 0.98f), Rgba(theme.accent, 0.98f),
                    false, TextAlign::Center, FontFamily::Display, ecoMode ? nullptr : &glowAccent, 7.f);
    }
    return;
  }

  // ==========================================================================
  // 6. GLASS DUAL (Kính Mờ Song Hành — ONE unified subtle-blur crystal card + wght=400 + Dial inside)
  // ==========================================================================
  if (style == ClockStyle::GlassDual) {
    float cardX = 180.f, cardY = 176.f, cardW = 920.f, cardH = 318.f;
    ui.DrawRoundedRectGlow(cardX, cardY, cardW, cardH, 34.f,
                           {0.008f, 0.020f, 0.082f, 0.30f}, 24.f, false);
    ui.DrawGlassRect(cardX, cardY, cardW, cardH, 34.f,
                     {0.0f, 0.0f, 0.0f, 0.04f}, {1.0f, 1.0f, 1.0f, 0.20f},
                     0.75f, 1, true);

    // Left Column
    float lx = cardX + 48.f;
    ui.DrawTextEx(kVnWeekdaysUpper[wday], lx, cardY + 50.f, 13, {1.f, 1.f, 1.f, 0.80f},
                  {1.f, 1.f, 1.f, 0.80f}, false, TextAlign::Left, FontFamily::Glass);

    std::string hm = std::string(hh) + ":" + std::string(mm);
    ColorRGBA digShadow{0.008f, 0.020f, 0.082f, ecoMode ? 0.25f : 0.36f};
    ui.DrawTextSweepGradient(hm, lx, cardY + 178.f, 126, TextAlign::Left, FontFamily::GlassRegular,
                             white, white, 0.33f, white, 0.66f, white, 1.0f,
                             &digShadow, 4.0f);

    float hmW = ui.MeasureText(hm, 126, FontFamily::GlassRegular);
    float rx = lx + hmW + 14.f;
    if (!is24Hour) {
      ui.DrawTextEx(period, rx, cardY + 132.f, 20, Rgba(theme.primary, 0.98f), Rgba(theme.primary, 0.98f),
                    false, TextAlign::Left, FontFamily::GlassSemi);
    }
    if (showSeconds) {
      ui.DrawTextEx(ss, rx, cardY + 176.f, 28, {1.f, 1.f, 1.f, 0.85f}, {1.f, 1.f, 1.f, 0.85f},
                    false, TextAlign::Left, FontFamily::GlassSemi);
    }

    char fullDateOnly[48];
    std::snprintf(fullDateOnly, sizeof(fullDateOnly), "%s Tháng %s, %s", dd, mo, yyyy);
    ui.DrawTextEx(kVnWeekdays[wday], lx, cardY + 224.f, 24, white, white, false,
                  TextAlign::Left, FontFamily::GlassSemi);
    ui.DrawTextEx(fullDateOnly, lx, cardY + 254.f, 18, {1.f, 1.f, 1.f, 0.85f},
                  {1.f, 1.f, 1.f, 0.85f}, false, TextAlign::Left, FontFamily::GlassSemi);

    // Local UTC offset label
    long gmtoff = tmNow.tm_gmtoff;
    int offH = static_cast<int>(gmtoff / 3600);
    char tzStr[24];
    std::snprintf(tzStr, sizeof(tzStr), "UTC%s%d", offH >= 0 ? "+" : "", offH);
    ui.DrawTextEx(tzStr, lx, cardY + 282.f, 13, {1.f, 1.f, 1.f, 0.70f},
                  {1.f, 1.f, 1.f, 0.70f}, false, TextAlign::Left, FontFamily::GlassSemi);

    // Right Column: Crystal-Clear Transparent Analog Dial inside the same card
    float acx = cardX + cardW - 178.f;
    float acy = cardY + cardH * 0.5f;
    float ar = 122.f;
    ui.DrawCircle(acx, acy, ar, {1.f, 1.f, 1.f, 0.01f}, {1.f, 1.f, 1.f, 0.26f}, 0.75f);
    for (int i = 0; i < 60; ++i) {
      bool isHr = (i % 5 == 0);
      float ang = (static_cast<float>(i) * 6.0f * kPi / 180.0f) - kPi * 0.5f;
      float rOut = ar * 0.93f;
      float rIn = isHr ? ar * 0.80f : ar * 0.88f;
      ui.DrawLine(acx + std::cos(ang) * rIn, acy + std::sin(ang) * rIn,
                  acx + std::cos(ang) * rOut, acy + std::sin(ang) * rOut,
                  isHr ? 2.4f : 1.0f, {1.f, 1.f, 1.f, isHr ? 0.95f : 0.42f});
    }
    float sec = static_cast<float>(tmNow.tm_sec) + smoothSecFrac_;
    float min = static_cast<float>(tmNow.tm_min) + sec / 60.0f;
    float hr = static_cast<float>(h24 % 12) + min / 60.0f;
    float hrAng = (hr / 12.0f) * 2.0f * kPi - kPi * 0.5f;
    float minAng = (min / 60.0f) * 2.0f * kPi - kPi * 0.5f;
    float secAng = (sec / 60.0f) * 2.0f * kPi - kPi * 0.5f;

    ui.DrawLine(acx - std::cos(hrAng) * 11.f, acy - std::sin(hrAng) * 11.f,
                acx + std::cos(hrAng) * ar * 0.48f, acy + std::sin(hrAng) * ar * 0.48f, 5.2f, {1, 1, 1, 0.96f});
    ui.DrawLine(acx - std::cos(minAng) * 15.f, acy - std::sin(minAng) * 15.f,
                acx + std::cos(minAng) * ar * 0.72f, acy + std::sin(minAng) * ar * 0.72f, 3.6f, {1, 1, 1, 0.96f});
    if (showSeconds) {
      ui.DrawLine(acx - std::cos(secAng) * 24.f, acy - std::sin(secAng) * 24.f,
                  acx + std::cos(secAng) * ar * 0.82f, acy + std::sin(secAng) * ar * 0.82f, 2.0f, Rgba(theme.accent, 0.98f));
    }
    ui.DrawCircle(acx, acy, 5.8f, Rgba(theme.accent, 1.0f), white, 1.6f);
    return;
  }

  // ==========================================================================
  // 7. GLASS CRYSTAL (Thủy Tinh Trong Suốt — crisp subtle blur card + 4-stop second-synced color sweep!)
  // ==========================================================================
  if (style == ClockStyle::GlassCrystal) {
    float cardW = 720.f, cardH = 336.f;
    float cardX = 640.f - cardW * 0.5f, cardY = 166.f;
    ui.DrawRoundedRectGlow(cardX, cardY, cardW, cardH, 34.f,
                           {0.008f, 0.020f, 0.082f, 0.30f}, 24.f, false);
    ui.DrawGlassRect(cardX, cardY, cardW, cardH, 34.f,
                     {0.0f, 0.0f, 0.0f, 0.04f}, {1.0f, 1.0f, 1.0f, 0.20f},
                     0.75f, 1, true);

    ui.DrawTextEx(kVnWeekdaysUpper[wday], 640.f, cardY + 52.f, 14, {1.f, 1.f, 1.f, 0.90f},
                  {1.f, 1.f, 1.f, 0.90f}, false, TextAlign::Center, FontFamily::Glass);

    float p = showSeconds ? std::clamp((static_cast<float>(tmNow.tm_sec) + smoothSecFrac_) / 60.0f, 0.0f, 1.0f) : 1.0f;
    float p1 = std::max(0.02f, p * 0.55f);
    float p2 = std::max(p1 + 0.005f, p);
    float p3 = std::min(1.0f, p2 + 0.10f);

    ColorRGBA c0{1.0f, 1.0f, 1.0f, 0.95f};
    ColorRGBA c1 = Rgba(theme.primary, 1.0f);
    ColorRGBA c2 = Rgba(theme.accent, 1.0f);
    ColorRGBA c3{1.0f, 1.0f, 1.0f, 0.52f};
    ColorRGBA sweepShadow{0.008f, 0.020f, 0.082f, ecoMode ? 0.28f : 0.42f};

    std::string hm = std::string(hh) + ":" + std::string(mm);
    float tx = showSeconds ? 592.f : 640.f;
    ui.DrawTextSweepGradient(hm, tx, cardY + 196.f, 144, TextAlign::Center, FontFamily::Glass,
                             c0, c1, p1, c2, p2, c3, p3, &sweepShadow, 5.0f);

    float hmW = ui.MeasureText(hm, 144, FontFamily::Glass);
    float rx = tx + hmW * 0.5f + 16.f;
    if (!is24Hour) {
      ui.DrawTextEx(period, rx, cardY + 124.f, 22, Rgba(theme.primary, 1.0f), Rgba(theme.accent, 1.0f),
                    false, TextAlign::Left, FontFamily::Glass);
    }
    if (showSeconds) {
      ui.DrawTextSweepGradient(ss, rx, cardY + 196.f, 46, TextAlign::Left, FontFamily::Glass,
                               c0, c1, p1, c2, p2, c3, p3, &sweepShadow, 4.0f);
    }

    // Translucent Seconds Progress Hairline (416px x 2.5px)
    float barW = 416.f, barX = 640.f - barW * 0.5f, barY = cardY + 240.f;
    ui.DrawRoundedRect(barX, barY, barW, 2.5f, 1.25f, {1.f, 1.f, 1.f, 0.25f}, {0, 0, 0, 0}, 0.f);
    ui.DrawRoundedRectGradient(barX, barY, std::max(5.f, barW * p), 2.5f, 1.25f,
                               Rgba(theme.primary, 0.95f), Rgba(theme.accent, 0.95f), false,
                               {0, 0, 0, 0}, 0.f);

    char fullDateOnly[48];
    std::snprintf(fullDateOnly, sizeof(fullDateOnly), "%s Tháng %s, %s", dd, mo, yyyy);
    ui.DrawTextEx(fullDateOnly, 640.f, cardY + 292.f, 20, {1.f, 1.f, 1.f, 0.90f},
                  {1.f, 1.f, 1.f, 0.90f}, false, TextAlign::Center, FontFamily::GlassSemi);
    return;
  }

  // ==========================================================================
  // 8. FALLING BARS (Thanh Sáng Rơi — 21 parallel glowing multi-color light bars per digit!)
  // ==========================================================================
  if (style == ClockStyle::FallingBars) {
    float dw = 114.f, dh = 182.f, gap = 22.f;
    float sdw = 60.f, sdh = 96.f;
    float totalW = (dw * 4 + gap * 2 + 44.f) + (showSeconds ? (26.f + sdw * 2 + 12.f) : 0.f);
    float sx = 640.f - totalW * 0.5f;
    float topY = 210.f;

    DrawFallingBarsDigit(ui, hh[0], 0, digitDropAnim_[0], sx, topY, dw, dh, theme.primary, theme.secondary, theme.accent, ecoMode);
    DrawFallingBarsDigit(ui, hh[1], 1, digitDropAnim_[1], sx + dw + gap, topY, dw, dh, theme.primary, theme.secondary, theme.accent, ecoMode);

    // Multi-color glowing colon bars
    float colX = sx + dw * 2 + gap + 12.f;
    float ca = colonLit ? 0.95f : 0.20f;
    if (colonLit && !ecoMode) {
      ui.DrawRoundedRectGlow(colX, topY + 42.f, 14.f, 26.f, 7.f, Rgba(theme.primary, 0.56f), 9.5f, true);
      ui.DrawRoundedRectGlow(colX, topY + 110.f, 14.f, 26.f, 7.f, Rgba(theme.accent, 0.56f), 9.5f, true);
    }
    ui.DrawRoundedRectGradient(colX, topY + 42.f, 14.f, 26.f, 7.f, Rgba(theme.primary, ca), Rgba(theme.accent, ca), true, {0, 0, 0, 0}, 0.f);
    ui.DrawRoundedRectGradient(colX, topY + 110.f, 14.f, 26.f, 7.f, Rgba(theme.accent, ca), Rgba(theme.secondary, ca), true, {0, 0, 0, 0}, 0.f);

    float mX = colX + 32.f;
    DrawFallingBarsDigit(ui, mm[0], 2, digitDropAnim_[2], mX, topY, dw, dh, theme.primary, theme.secondary, theme.accent, ecoMode);
    DrawFallingBarsDigit(ui, mm[1], 3, digitDropAnim_[3], mX + dw + gap, topY, dw, dh, theme.primary, theme.secondary, theme.accent, ecoMode);

    if (showSeconds || !is24Hour) {
      float sX = mX + dw * 2 + gap + 26.f;
      if (!is24Hour) {
        ui.DrawTextEx(period, sX, topY + 54.f, 22, Rgba(theme.secondary, 0.96f), Rgba(theme.secondary, 0.96f),
                      false, TextAlign::Left, FontFamily::Display, ecoMode ? nullptr : &glowSecondary, 6.f);
      }
      if (showSeconds) {
        DrawFallingBarsDigit(ui, ss[0], 4, digitDropAnim_[4], sX, topY + dh - sdh, sdw, sdh, theme.accent, theme.primary, theme.secondary, ecoMode);
        DrawFallingBarsDigit(ui, ss[1], 5, digitDropAnim_[5], sX + sdw + 12.f, topY + dh - sdh, sdw, sdh, theme.secondary, theme.accent, theme.primary, ecoMode);
      }
    }

    ui.DrawTextEx(dateStr, 640.f, 474.f, 22, {0.95f, 0.96f, 1.0f, 0.90f}, {0.95f, 0.96f, 1.0f, 0.90f},
                  false, TextAlign::Center, FontFamily::GlassSemi, ecoMode ? nullptr : &glowPrimary, 7.f);
    return;
  }

  // ==========================================================================
  // 9. MINIMAL (Tối Giản Khổng Lồ — PlusJakartaSans SemiBold + dual-tone gradient + soft grey dots!)
  // ==========================================================================
  if (style == ClockStyle::Minimal) {
    ColorRGBA hourTop{0.38f, 0.855f, 1.0f, 1.0f};    // #61daff
    ColorRGBA hourBot{0.357f, 0.482f, 1.0f, 1.0f};   // #5b7bff
    ColorRGBA minTop{1.0f, 0.729f, 0.412f, 1.0f};    // #ffba69
    ColorRGBA minBot{1.0f, 0.420f, 0.545f, 1.0f};    // #ff6b8b
    ColorRGBA dotCol{0.612f, 0.639f, 0.686f, 0.94f}; // #9ca3af
    ColorRGBA ampmCol{0.953f, 0.812f, 0.408f, 1.0f}; // #f3cf68
    ColorRGBA secCol{0.176f, 0.831f, 0.749f, 1.0f};  // #2dd4bf
    ColorRGBA dateCol{0.722f, 0.431f, 0.961f, 0.98f};// #b86ef5

    int bigPx = 192;
    float hhW = ui.MeasureText(hh, bigPx, FontFamily::GlassSemi);
    float mmW = ui.MeasureText(mm, bigPx, FontFamily::GlassSemi);
    float colonSpan = 48.f;
    float ssW = showSeconds ? ui.MeasureText(ss, 48, FontFamily::GlassSemi) + 18.f : (!is24Hour ? 54.f : 0.f);
    float startX = 640.f - (hhW + colonSpan + mmW + ssW) * 0.5f;
    float baseY = 398.f;

    ui.DrawTextEx(hh, startX, baseY, bigPx, hourTop, hourBot, true, TextAlign::Left, FontFamily::GlassSemi);

    float colX = startX + hhW + colonSpan * 0.5f;
    ui.DrawCircle(colX, baseY - 94.f, 10.5f, dotCol, {0, 0, 0, 0}, 0.f);
    ui.DrawCircle(colX, baseY - 36.f, 10.5f, dotCol, {0, 0, 0, 0}, 0.f);

    float mmX = startX + hhW + colonSpan;
    ui.DrawTextEx(mm, mmX, baseY, bigPx, minTop, minBot, true, TextAlign::Left, FontFamily::GlassSemi);

    float sideX = mmX + mmW + 18.f;
    if (!is24Hour) {
      ui.DrawTextEx(period, sideX, baseY - 110.f, 28, ampmCol, ampmCol, false, TextAlign::Left, FontFamily::GlassSemi);
    }
    if (showSeconds) {
      ui.DrawTextEx(ss, sideX, baseY - 4.f, 48, secCol, secCol, false, TextAlign::Left, FontFamily::GlassSemi);
    }

    ui.DrawTextEx(dateStr, 640.f, 476.f, 26, dateCol, dateCol, false, TextAlign::Center, FontFamily::GlassSemi);
    return;
  }

  // ==========================================================================
  // 10. DEFAULT: DIGITAL NEON 80s (Smooth 2D Gaussian halo + floor-clipped reflection!)
  // ==========================================================================
  {
    int bigPx = 158;
    float baseY = 342.f;
    float hhW = ui.MeasureText(hh, bigPx, FontFamily::Display);
    float colW = ui.MeasureText(":", bigPx, FontFamily::Display) + 16.f;
    float mmW = ui.MeasureText(mm, bigPx, FontFamily::Display);
    float secW = showSeconds ? (ui.MeasureText(ss, 54, FontFamily::Display) + 22.f) : (!is24Hour ? 56.f : 0.f);
    float startX = 640.f - (hhW + colW + mmW + secW) * 0.5f;

    ui.DrawTextEx(hh, startX, baseY, bigPx, white, white, false, TextAlign::Left,
                  FontFamily::Display, ecoMode ? nullptr : &glowPrimary, 13.f,
                  ecoMode ? nullptr : &glowSecondary);

    float colAlpha = (!ecoMode && tmNow.tm_sec % 2 == 1) ? 0.65f : 1.0f;
    ColorRGBA colNeon = Rgba(theme.primary, colAlpha);
    ColorRGBA colGlow1 = Rgba(theme.primary, glowPrimary.a * colAlpha);
    ColorRGBA colGlow2 = Rgba(theme.secondary, glowSecondary.a * colAlpha);
    ui.DrawTextEx(":", startX + hhW + colW * 0.5f, baseY - 8.f, bigPx, colNeon, colNeon,
                  false, TextAlign::Center, FontFamily::Display,
                  ecoMode ? nullptr : &colGlow1, 13.f,
                  ecoMode ? nullptr : &colGlow2);

    float mmX = startX + hhW + colW;
    ui.DrawTextEx(mm, mmX, baseY, bigPx, white, white, false, TextAlign::Left,
                  FontFamily::Display, ecoMode ? nullptr : &glowPrimary, 13.f,
                  ecoMode ? nullptr : &glowSecondary);

    float sideX = mmX + mmW + 18.f;
    if (!is24Hour) {
      ui.DrawTextEx(period, sideX, baseY - 82.f, 24, Rgba(theme.primary, 0.98f), Rgba(theme.primary, 0.98f),
                    false, TextAlign::Left, FontFamily::Display, ecoMode ? nullptr : &glowPrimary, 7.f);
    }
    if (showSeconds) {
      ui.DrawTextEx(ss, sideX, baseY - 2.f, 54, Rgba(theme.accent, 0.98f), Rgba(theme.accent, 0.98f),
                    false, TextAlign::Left, FontFamily::Display, ecoMode ? nullptr : &glowAccent, 9.f,
                    ecoMode ? nullptr : &glowSecondary);
    }

    // Vertically-flipped floor reflection strictly BELOW floor line `refTopY = baseY + 6.f`
    float refTopY = baseY + 6.f;
    ColorRGBA refCol = Rgba(theme.primary, 0.45f);
    ui.DrawTextReflected(hh, startX, refTopY, bigPx, refCol, TextAlign::Left, FontFamily::Display,
                         0.58f, 0.44f, ecoMode ? nullptr : &glowPrimary);
    ui.DrawTextReflected(":", startX + hhW + colW * 0.5f, refTopY + 8.f * 0.58f, bigPx,
                         Rgba(theme.primary, 0.45f * colAlpha), TextAlign::Center, FontFamily::Display,
                         0.58f, 0.42f * colAlpha, ecoMode ? nullptr : &colGlow1);
    ui.DrawTextReflected(mm, mmX, refTopY, bigPx, refCol, TextAlign::Left, FontFamily::Display,
                         0.58f, 0.44f, ecoMode ? nullptr : &glowPrimary);
    if (showSeconds) {
      ui.DrawTextReflected(ss, sideX, refTopY + 2.f * 0.58f, 54, Rgba(theme.accent, 0.42f), TextAlign::Left,
                           FontFamily::Display, 0.58f, 0.36f, ecoMode ? nullptr : &glowAccent);
    }

    ui.DrawTextEx(dateStr, 640.f, 496.f, 24, {0.94f, 0.96f, 1.0f, 0.95f}, {0.94f, 0.96f, 1.0f, 0.95f},
                  false, TextAlign::Center, FontFamily::Bold, ecoMode ? nullptr : &glowSecondary, 7.f);
  }
}

} // namespace neon85
