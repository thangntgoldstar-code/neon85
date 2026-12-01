#pragma once

#include "types.hpp"
#include "ui_renderer.hpp"
#include <ctime>
#include <string>

namespace neon85 {

std::string FormatVietnameseDate(const std::tm& tmNow);

class ClockFacesRenderer {
public:
  void Render(UiRenderer& ui, const std::tm& tmNow, float timeSec, float dt,
              ClockStyle style, bool is24Hour, bool showSeconds,
              bool ecoMode, const PaletteTheme& theme);

private:
  // Smooth fractional sub-second tracker synchronized to tmNow.tm_sec
  int lastSecObserved_ = -1;
  float smoothSecFrac_ = 0.0f;

  // State for FallingBars 21-bar drop animation
  char lastDigits_[6] = {'0', '0', '0', '0', '0', '0'};
  float digitDropAnim_[6] = {1.f, 1.f, 1.f, 1.f, 1.f, 1.f};

  // State for 3D Split-Flap Flip cards (0=hh, 1=mm, 2=ss)
  std::string flipCurr_[3] = {"00", "00", "00"};
  std::string flipPrev_[3] = {"00", "00", "00"};
  float flipAnim_[3] = {1.f, 1.f, 1.f};
};

} // namespace neon85
