#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace neon85 {

enum class AppMode : int {
  Clock = 0,
  Calendar,
  Stopwatch,
  Timer,
  Alarms,
  World,
  Count
};

enum class X55Button : int {
  Up = 0,
  Down,
  Left,
  Right,
  A,
  B,
  X,
  Y,
  L1,
  L2,
  R1,
  R2,
  Select,
  Start
};

enum class ClockStyle : int {
  Digital = 0,
  Segment,
  Flip,
  Analog,
  Matrix,
  Radar,
  GlassDual,
  GlassCrystal,
  FallingBars,
  Minimal,
  Count
};

enum class BackdropStyle : int {
  Grid = 0,
  Warp,
  Wave,
  Rain,
  Aurora,
  Fluid,
  Ribbon,
  Bubbles,
  Matrix,
  Highway,
  Tunnel,
  Fireflies,
  Prism,
  Void,
  Count
};

enum class NeonPalette : int {
  Outrun = 0,
  Cyberblue,
  Sunset,
  Emerald,
  Ultraviolet,
  Crimson,
  Amber,
  Ice,
  Sakura,
  Cobalt,
  Gold,
  Mint,
  Prism,
  Spectrum,
  Coralwave,
  Tropical,
  AuroraBright,
  Rubyviolet,
  Count
};

enum class AlarmSoundId : int {
  Outrun = 0,
  Laser,
  Midnight,
  Crystal,
  Quartz,
  Count
};

enum class HudVisibilityMode : int {
  Always = 0,
  Auto,
  Hidden,
  Count
};

struct ColorRGB {
  float r = 1.0f;
  float g = 1.0f;
  float b = 1.0f;
};

struct ColorRGBA {
  float r = 1.0f;
  float g = 1.0f;
  float b = 1.0f;
  float a = 1.0f;
};

struct PaletteTheme {
  NeonPalette id;
  const char* key;
  const char* name;
  ColorRGB primary;
  ColorRGB secondary;
  ColorRGB accent;
  ColorRGB skyTop;
  ColorRGB skyMid;
  ColorRGB skyHorizon;
};

struct BackdropMeta {
  BackdropStyle id;
  const char* key;
  const char* label;
  const char* desc;
};

struct ClockStyleMeta {
  ClockStyle id;
  const char* label;
  const char* shortLabel;
};

struct AlarmSoundMeta {
  AlarmSoundId id;
  const char* key;
  const char* name;
  const char* desc;
};

struct AlarmItem {
  std::string id;
  int hour = 7;
  int minute = 0;
  std::string label = "Thức dậy";
  bool enabled = true;
  bool days[7] = {false, true, true, true, true, true, false}; // 0=CN..6=T7
  AlarmSoundId sound = AlarmSoundId::Outrun;
};

struct WorldCity {
  std::string id;
  std::string name;
  std::string country;
  int utcOffsetMinutes = 420; // e.g., +7h = 420
  float lat = 10.82f;
  float lng = 106.63f;
};

struct WeatherLocation {
  std::string name = "TP. Hồ Chí Minh";
  std::string country = "Việt Nam";
  double latitude = 10.8231;
  double longitude = 106.6297;
};

struct WeatherForecastDay {
  std::string date;
  int weatherCode = 0;
  int tempMax = 32;
  int tempMin = 24;
};

struct WeatherData {
  bool valid = false;
  std::string locationName;
  int temperature = 30;
  int apparentTemperature = 33;
  int humidity = 70;
  int windSpeed = 12;
  int weatherCode = 1;
  bool isDay = true;
  std::vector<WeatherForecastDay> daily;
};

struct BatteryStatusInfo {
  int level = 100;
  bool charging = false;
  bool supported = false;
};

struct ClockSettings {
  ClockStyle clockStyle = ClockStyle::Digital;
  BackdropStyle backdropStyle = BackdropStyle::Grid;
  bool autoBackdrop = false;
  bool is24Hour = true;
  bool showSeconds = true;
  bool ecoMode = false;
  NeonPalette palette = NeonPalette::Outrun;
  bool autoPalette = false;
  bool scanlines = true;
  HudVisibilityMode hudMode = HudVisibilityMode::Auto;
  bool buttonSound = true;
  bool xboxLayout = false;
};

} // namespace neon85
