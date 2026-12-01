#pragma once

#include "types.hpp"
#include <GLES3/gl3.h>
#include <string>
#include <vector>

namespace neon85 {

class ShaderBackdrop {
public:
  ShaderBackdrop() = default;
  ~ShaderBackdrop();

  bool Init(int width, int height, const std::string& fontSearchDir = "");
  void Shutdown();

  void Render(BackdropStyle currStyle, BackdropStyle prevStyle, float mixAlpha,
              const PaletteTheme& theme, float timeSec, bool ecoMode, bool scanlines);

  // Silky multi-pass upsampled ~9px frosted glass texture (for HUD, Dock, Drawer, Modals)
  GLuint BlurredTexture() const { return halfWideTex_ ? halfWideTex_ : blurTexB_; }
  // Smooth half-res ~2.5px subtle optical glass texture (for GlassDual & GlassCrystal)
  GLuint SubtleBlurredTexture() const { return halfCrispTex_ ? halfCrispTex_ : halfWideTex_; }

private:
  struct BatchVertex {
    float x, y;
    float r, g, b, a;
  };

  void InitMatrixAtlas(const std::string& fontSearchDir);

  void BatchLine(float x1, float y1, float x2, float y2, float thickness,
                 float r, float g, float b, float a);
  void BatchLineGlow(float x1, float y1, float x2, float y2, float coreThick, float glowSpread,
                     float r, float g, float b, float a);
  void BatchRect(float x, float y, float w, float h, float r, float g, float b, float a);
  void BatchRectVGrad(float x, float y, float w, float h,
                      float rTop, float gTop, float bTop, float aTop,
                      float rBot, float gBot, float bBot, float aBot);
  void BatchQuadGrad(float x0, float y0, float r0, float g0, float b0, float a0,
                     float x1, float y1, float r1, float g1, float b1, float a1,
                     float x2, float y2, float r2, float g2, float b2, float a2,
                     float x3, float y3, float r3, float g3, float b3, float a3);
  void BatchTri(float x0, float y0, float x1, float y1, float x2, float y2,
                float r, float g, float b, float a);
  void BatchCircleGlow(float cx, float cy, float radius, float r, float g, float b, float aCenter, int segs = 20);
  void BatchBokehCircle(float cx, float cy, float radius, float r, float g, float b, float alpha, int segs = 28);
  void FlushBatch(bool additive);

  void DrawOverlayForStyle(BackdropStyle style, const PaletteTheme& theme,
                           float timeSec, bool ecoMode, float alphaScale);

  GLuint progBackdrop_ = 0;
  GLuint progBlur_ = 0;
  GLuint progUpsample_ = 0;
  GLuint progBatch_ = 0;
  GLuint vao_ = 0;
  GLuint vbo_ = 0;
  GLuint batchVao_ = 0;
  GLuint batchVbo_ = 0;
  GLuint matrixAtlasTex_ = 0;
  std::vector<BatchVertex> batchVerts_;

  // Main FBO (1280x720)
  GLuint mainFbo_ = 0;
  GLuint mainTex_ = 0;
  // Half-res FBOs (640x360) for smooth ~2.5px subtle glass + wide upsampled glass
  GLuint halfTempFbo_ = 0;
  GLuint halfTempTex_ = 0;
  GLuint halfCrispFbo_ = 0;
  GLuint halfCrispTex_ = 0;
  GLuint halfWideFbo_ = 0;
  GLuint halfWideTex_ = 0;
  // Quarter-res ping-pong blur FBOs (320x180)
  GLuint blurFboA_ = 0;
  GLuint blurTexA_ = 0;
  GLuint blurFboB_ = 0;
  GLuint blurTexB_ = 0;

  int width_ = 1280;
  int height_ = 720;

  GLint uResolution_ = -1;
  GLint uTime_ = -1;
  GLint uStyleA_ = -1;
  GLint uStyleB_ = -1;
  GLint uMix_ = -1;
  GLint uEco_ = -1;
  GLint uScanlines_ = -1;
  GLint uPrimary_ = -1;
  GLint uSecondary_ = -1;
  GLint uAccent_ = -1;
  GLint uSkyTop_ = -1;
  GLint uSkyMid_ = -1;
  GLint uSkyHorizon_ = -1;
  GLint uMatrixAtlas_ = -1;

  GLint uBlurTex_ = -1;
  GLint uBlurDir_ = -1;
  GLint uUpTex_ = -1;
  GLint uUpTexel_ = -1;
  GLint uBatchScreen_ = -1;
};

} // namespace neon85
