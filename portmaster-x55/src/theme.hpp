#pragma once

#include "types.hpp"
#include <string>
#include <vector>

namespace neon85 {

const PaletteTheme& GetPaletteTheme(NeonPalette p);
const BackdropMeta& GetBackdropMeta(BackdropStyle b);
const ClockStyleMeta& GetClockStyleMeta(ClockStyle c);
const AlarmSoundMeta& GetAlarmSoundMeta(AlarmSoundId s);

class SmoothPaletteState {
public:
  void SetTarget(NeonPalette p, float durationSec);
  void Update(float dt);
  PaletteTheme Current() const;

private:
  PaletteTheme current_ = GetPaletteTheme(NeonPalette::Outrun);
  PaletteTheme from_ = GetPaletteTheme(NeonPalette::Outrun);
  PaletteTheme to_ = GetPaletteTheme(NeonPalette::Outrun);
  float elapsed_ = 1.0f;
  float duration_ = 0.24f;
  bool initialized_ = false;
};

BatteryStatusInfo ReadRocknixBattery();

void LoadSettings(const std::string& path, ClockSettings& settings,
                  std::vector<AlarmItem>& alarms, std::vector<WorldCity>& cities,
                  WeatherLocation& weatherLoc, int& timerTotalSec, AlarmSoundId& timerSound);

void SaveSettings(const std::string& path, const ClockSettings& settings,
                  const std::vector<AlarmItem>& alarms, const std::vector<WorldCity>& cities,
                  const WeatherLocation& weatherLoc, int timerTotalSec, AlarmSoundId timerSound);

std::vector<WorldCity> DefaultWorldCities();
std::vector<WorldCity> CatalogWorldCities();

} // namespace neon85
