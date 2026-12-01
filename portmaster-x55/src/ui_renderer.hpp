#pragma once

#include "types.hpp"
#include <GLES3/gl3.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <string>
#include <unordered_map>

namespace neon85 {

enum class TextAlign {
  Left,
  Center,
  Right
};

enum class FontFamily {
  Regular = 0, // ChakraPetch-Regular / NotoSans-Regular
  Bold,        // ChakraPetch-Bold / NotoSans-Bold
  Display,     // Orbitron-Variable (wght=800 Extrabold)
  Glass,       // PlusJakartaSans-Variable (wght=700 Bold)
  GlassSemi,   // PlusJakartaSans-Variable (wght=600 SemiBold)
  GlassRegular // PlusJakartaSans-Variable (wght=400 Regular)
};

enum class UiIcon {
  Sun = 0,
  CloudSun,
  Cloud,
  CloudRain,
  CloudLightning,
  CloudSnow,
  CloudFog,
  Layers,
  Palette,
  Clock,
  Calendar,
  Timer,
  Hourglass,
  AlarmClock,
  Globe,
  Volume2,
  VolumeX,
  SlidersHorizontal,
  Leaf,
  Play,
  Pause,
  Flag,
  RotateCcw,
  ChevronUp,
  ChevronDown,
  ChevronLeft,
  ChevronRight,
  Plus,
  Trash2,
  Bell,
  BellRing,
  Music2,
  MapPin,
  Search,
  RefreshCw,
  ArrowLeft,
  Check,
  Moon,
  Droplets,
  Wind,
  Eye,
  EyeOff,
  Sparkles,
  Gamepad2,
  HelpCircle,
  Info,
  X,
  BatteryCharging
};

struct Vec2 {
  float x = 0.0f;
  float y = 0.0f;
};

class UiRenderer {
public:
  UiRenderer() = default;
  ~UiRenderer();

  bool Init(int screenW, int screenH, const std::string& fontSearchDir);
  void Shutdown();

  void BeginFrame(GLuint blurredWideTex, GLuint blurredSubtleTex = 0);

  void SetAdditive(bool enabled);

  // Rounded rectangles with optional gradient, frosted glass blur (wide vs subtle), bevel sheen
  void DrawRoundedRect(float x, float y, float w, float h, float radius,
                       const ColorRGBA& fill, const ColorRGBA& border,
                       float borderWidth = 1.0f, bool frostedGlass = false,
                       bool bevelSheen = false);

  void DrawRoundedRectGradient(float x, float y, float w, float h, float radius,
                               const ColorRGBA& fillA, const ColorRGBA& fillB,
                               bool verticalGrad, const ColorRGBA& border,
                               float borderWidth = 1.0f, bool frostedGlass = false,
                               bool bevelSheen = false);

  // Frosted glass panel with explicit blur level (0=none, 1=subtle ~2.5px, 2=wide ~9px)
  void DrawGlassRect(float x, float y, float w, float h, float radius,
                     const ColorRGBA& fill, const ColorRGBA& border,
                     float borderWidth = 0.75f, int frostedLevel = 1,
                     bool bevelSheen = true);

  // Continuous Gaussian outer halo / drop shadow around a rounded rectangle
  void DrawRoundedRectGlow(float x, float y, float w, float h, float radius,
                           const ColorRGBA& color, float glowSigma,
                           bool additive = true);

  // Analytic continuous Gaussian radial glow (outer halo / aura)
  void DrawRadialGlow(float cx, float cy, float radius, const ColorRGBA& color,
                      bool additive = true, float falloffPow = 2.0f);

  // Smooth AA lines, dashed circles, rings, arcs, and arbitrary/SDF polygons
  void DrawLine(float x1, float y1, float x2, float y2, float thickness,
                const ColorRGBA& color, const ColorRGBA* glowColor = nullptr,
                float glowThickness = 0.0f);

  void DrawCircle(float cx, float cy, float radius, const ColorRGBA& fill,
                  const ColorRGBA& border, float borderW = 0.0f);

  void DrawArc(float cx, float cy, float radius, float thickness,
               float startAngleRad, float endAngleRad,
               const ColorRGBA& color, bool roundedCaps = true,
               const ColorRGBA* glowColor = nullptr, float glowSpread = 10.0f,
               const ColorRGBA* colorB = nullptr, const ColorRGBA* colorC = nullptr);

  void DrawDashedCircle(float cx, float cy, float radius, float thickness,
                        int segments, float dashRatio, const ColorRGBA& color);

  void DrawPolygon(const Vec2* pts, int count, const ColorRGBA& color, bool additive = false);

  // Anti-aliased convex polygon with continuous Gaussian outer neon bloom & optional vertical fade
  void DrawPolygonSdf(const Vec2* pts, int count, const ColorRGBA& color,
                      float glowSigma = 0.0f, bool additive = false,
                      float mirrorOriginY = 0.0f, float mirrorFadeH = 0.0f);

  // Weather & UI Vector Icons (Lucide 2px outline parity)
  void DrawIcon(UiIcon icon, float cx, float cy, float size, const ColorRGBA& color,
                const ColorRGBA* glowColor = nullptr);

  UiIcon MapWmoToIcon(int wmoCode, bool isDay = true) const;

  // Typography
  float MeasureText(const std::string& utf8, int pxSize, FontFamily font);
  float MeasureText(const std::string& utf8, int pxSize, bool bold = false, bool displayFont = false);

  void DrawTextEx(const std::string& utf8, float x, float y, int pxSize,
                  const ColorRGBA& colorA, const ColorRGBA& colorB, bool verticalGradient,
                  TextAlign align, FontFamily font,
                  const ColorRGBA* glowColor = nullptr, float glowRadius = 10.0f,
                  const ColorRGBA* outerGlowColor = nullptr);

  void DrawText(const std::string& utf8, float x, float y, int pxSize,
                const ColorRGBA& color, TextAlign align = TextAlign::Left,
                bool bold = false, const ColorRGBA* glowColor = nullptr,
                bool displayFont = false);

  // Horizontal 4-stop gradient sweep text (for GlassCrystal second-synced sweep)
  void DrawTextSweepGradient(const std::string& utf8, float x, float y, int pxSize,
                             TextAlign align, FontFamily font,
                             const ColorRGBA& c0, const ColorRGBA& c1, float p1,
                             const ColorRGBA& c2, float p2,
                             const ColorRGBA& c3, float p3,
                             const ColorRGBA* shadowColor = nullptr, float shadowOffsetY = 4.0f);

  // Vertically mirrored & alpha-faded soft floor reflection anchored below topY
  void DrawTextReflected(const std::string& utf8, float x, float topY, int pxSize,
                         const ColorRGBA& color, TextAlign align, FontFamily font,
                         float scaleY = 0.58f, float maxAlpha = 0.44f,
                         const ColorRGBA* glowColor = nullptr);

  // Curved text orbiting along a circle centered at (cx, cy)
  void DrawCircularText(const std::string& utf8, float cx, float cy, float radius,
                        float centerAngleRad, int pxSize, const ColorRGBA& color,
                        FontFamily font, float letterSpacingPx = 2.0f,
                        const ColorRGBA* glowColor = nullptr);

  void SetClip(float x, float y, float w, float h);
  void ClearClip();
  void DrawCrtOverlay(float timeSec);

private:
  struct Glyph {
    GLuint tex = 0;
    GLuint glowTex = 0;
    int w = 0;
    int h = 0;
    int glowW = 0;
    int glowH = 0;
    int glowPad = 0;
    int bearingX = 0;
    int bearingY = 0;
    int advance = 0;
  };

  const Glyph& GetGlyph(uint32_t codepoint, int pxSize, FontFamily font);
  void DrawTextCore(const std::string& utf8, float penX, float baseY, int pxSize,
                    FontFamily font, const ColorRGBA& cA, const ColorRGBA& cB,
                    bool vertGrad, bool horizGrad, float gradMinX, float gradMaxX,
                    float gradMinY, float gradMaxY, float mirrorOriginY, float mirrorScaleY,
                    float mirrorFadeHeight, bool mirrorClip,
                    bool useGlowTex = false, float glowExpand = 0.0f);

  void DrawRoundedRectInternal(float x, float y, float w, float h, float radius,
                               const ColorRGBA& fillA, const ColorRGBA& fillB,
                               int gradMode, const ColorRGBA& border,
                               float borderWidth, int frostedLevel, bool bevelSheen,
                               float glowSigma);

  int screenW_ = 1280;
  int screenH_ = 720;
  GLuint blurTex_ = 0;
  GLuint subtleBlurTex_ = 0;

  GLuint progRect_ = 0;
  GLuint progGlow_ = 0;
  GLuint progLine_ = 0;
  GLuint progArc_ = 0;
  GLuint progPoly_ = 0;
  GLuint progPolySdf_ = 0;
  GLuint progText_ = 0;
  GLuint progCrt_ = 0;
  GLuint vao_ = 0;
  GLuint vbo_ = 0;

  FT_Library ftLib_ = nullptr;
  FT_Face faceRegular_ = nullptr;
  FT_Face faceBold_ = nullptr;
  FT_Face faceDisplay_ = nullptr;
  FT_Face faceGlass_ = nullptr;
  FT_Face faceGlassSemi_ = nullptr;
  FT_Face faceGlassRegular_ = nullptr;
  std::unordered_map<uint64_t, Glyph> glyphCache_;
};

} // namespace neon85
