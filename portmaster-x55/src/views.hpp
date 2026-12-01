#pragma once

#include "lunar_calendar.hpp"
#include "types.hpp"
#include "ui_renderer.hpp"
#include "weather_client.hpp"
#include <ctime>
#include <string>
#include <vector>

namespace neon85 {

struct RectF {
  float x = 0.0f;
  float y = 0.0f;
  float w = 0.0f;
  float h = 0.0f;
  bool Contains(float px, float py) const {
    return px >= x && px <= x + w && py >= y && py <= y + h;
  }
};

struct LapRecord {
  int index = 1;
  uint64_t lapMs = 0;
  uint64_t totalMs = 0;
};

struct AppRuntimeState {
  AppMode mode = AppMode::Clock;
  ClockSettings settings;
  BatteryStatusInfo battery;
  float uiTimeSec = 0.0f;

  // HUD visibility & toast
  bool autoControlsVisible = true;
  float autoControlsTimer = 3.5f;
  std::string hudToastText;
  float hudToastTimer = 0.0f;

  // Weather overlay
  bool weatherOpen = false;
  bool weatherCityPickerOpen = false;
  int weatherCityFocusIdx = 0;
  WeatherLocation weatherLoc;
  WeatherClient weatherClient;

  // Calendar state
  int calViewYear = 2026;
  int calViewMonth = 1; // 1..12
  int calSelDay = 1;
  int calSelMonth = 1;
  int calSelYear = 2026;

  // Persistent Stopwatch state
  bool swRunning = false;
  uint64_t swAccumMs = 0;
  uint64_t swStartMs = 0;
  std::vector<LapRecord> swLaps;
  int swLapScroll = 0;

  // Persistent Countdown Timer state
  int timerTotalSec = 300;
  int timerRemainSec = 300;
  bool timerRunning = false;
  bool timerFinished = false;
  double timerLastTickSec = 0.0;
  AlarmSoundId timerSound = AlarmSoundId::Outrun;
  bool timerSoundModalOpen = false;
  int timerSoundFocus = 0;

  // Alarms state
  std::vector<AlarmItem> alarms;
  int alarmFocusIdx = 0;
  int alarmActionFocus = 1; // 0=preview, 1=toggle, 2=delete
  bool alarmModalOpen = false;
  int newAlarmHour = 7;
  int newAlarmMin = 0;
  int newAlarmLabelIdx = 0;
  bool newAlarmDays[7] = {false, true, true, true, true, true, false};
  AlarmSoundId newAlarmSound = AlarmSoundId::Outrun;
  int newAlarmRow = 0; // 0=hr, 1=min, 2=label, 3=days, 4=sound, 5=btns
  int newAlarmDayFocus = 1;
  int newAlarmBtnFocus = 0;
  std::string ringingAlarmId;
  std::string ringingAlarmTime;
  std::string ringingAlarmLabel;
  int lastAlarmCheckMinuteKey = -1;

  // World clock state
  std::vector<WorldCity> worldCities;
  std::vector<WorldCity> worldCatalog;
  int worldFocusIdx = 0;
  bool worldMapMode = false;
  int worldMapCatalogIdx = 0;
  bool worldCatalogModalOpen = false;
  int worldCatalogFocusIdx = 0;
  int worldRegionTab = 0; // 0=All, 1=Asia, 2=Europe, 3=Africa, 4=Americas, 5=Oceania

  // Settings Drawer
  bool settingsOpen = false;
  int settingsFocusIdx = 0;
  int settingsScrollY = 0;

  // Guide + About tabbed modal
  bool guideOpen = false;
  int guideTab = 0; // 0=guide, 1=about
  int guideScrollY = 0;

  // Exit confirm modal
  bool exitConfirmOpen = false;
  int exitBtnFocus = 1; // 0=stay, 1=exit
  bool shouldQuit = false;
};

constexpr int kSettingsItemCount = 55;

// Shared layout & navigation helpers (keep rendering & D-Pad/touch hit-testing 100% synced)
RectF GetSettingsItemBounds(int idx); // un-scrolled coordinates inside drawer (panel x=812..1280)
int StepSettingsFocus(int currentIdx, X55Button dir);
Vec2 ProjectWorldMap(float lng, float lat); // projects onto logical 1280x720 map area
std::vector<int> GetFilteredWorldCatalogIndices(const AppRuntimeState& st);

void InitAppStateDefaults(AppRuntimeState& st, const std::tm& tmNow);

void RenderHeaderAndDock(UiRenderer& ui, const AppRuntimeState& st, const PaletteTheme& theme);
void RenderCalendarView(UiRenderer& ui, const AppRuntimeState& st, const std::tm& tmNow, const PaletteTheme& theme);
void RenderStopwatchView(UiRenderer& ui, const AppRuntimeState& st, uint64_t nowMs, const PaletteTheme& theme);
void RenderTimerView(UiRenderer& ui, const AppRuntimeState& st, const PaletteTheme& theme);
void RenderAlarmsView(UiRenderer& ui, const AppRuntimeState& st, const std::tm& tmNow, const PaletteTheme& theme);
void RenderWorldClockView(UiRenderer& ui, const AppRuntimeState& st, std::time_t unixNow, const PaletteTheme& theme);
void RenderWeatherView(UiRenderer& ui, const AppRuntimeState& st, const PaletteTheme& theme);
void RenderSettingsDrawer(UiRenderer& ui, const AppRuntimeState& st, const PaletteTheme& theme);
void RenderGuideModal(UiRenderer& ui, const AppRuntimeState& st, const PaletteTheme& theme);
void RenderOverlays(UiRenderer& ui, const AppRuntimeState& st, const PaletteTheme& theme);

} // namespace neon85
