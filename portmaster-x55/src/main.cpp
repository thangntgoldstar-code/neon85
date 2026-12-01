#include "audio_engine.hpp"
#include "clock_faces.hpp"
#include "shader_backdrop.hpp"
#include "theme.hpp"
#include "types.hpp"
#include "ui_renderer.hpp"
#include "views.hpp"
#include "weather_client.hpp"

#include <GLES3/gl3.h>
#include <SDL2/SDL.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <limits.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace neon85 {
namespace {

std::atomic<bool> gSignalQuit{false};
void OnTermSignal(int /*sig*/) { gSignalQuit.store(true); }

constexpr int kScreenW = 1280;
constexpr int kScreenH = 720;

void EnsureDir(const std::string& path) {
  mkdir(path.c_str(), 0755);
}

std::string ResolveExecutableDir() {
  char buf[PATH_MAX] = {};
  ssize_t len = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
  if (len > 0) {
    buf[len] = '\0';
    std::string exePath(buf);
    auto slash = exePath.find_last_of('/');
    if (slash != std::string::npos) {
      return exePath.substr(0, slash);
    }
  }
  return ".";
}

std::string SetupPortableEnvironment() {
  std::string baseDir = ResolveExecutableDir();
  if (chdir(baseDir.c_str()) != 0) {
    baseDir = ".";
  }
  std::string confDir = baseDir + "/conf";
  std::string cacheDir = confDir + "/cache";
  EnsureDir(confDir);
  EnsureDir(cacheDir);
  EnsureDir(cacheDir + "/mesa");
  EnsureDir(confDir + "/xdg_config");
  EnsureDir(confDir + "/xdg_data");
  EnsureDir(confDir + "/xdg_state");

  // Keep every user config, SDL state, and Mesa/Panfrost shader cache inside PortMaster folder
  setenv("HOME", confDir.c_str(), 1);
  setenv("XDG_CONFIG_HOME", (confDir + "/xdg_config").c_str(), 1);
  setenv("XDG_DATA_HOME", (confDir + "/xdg_data").c_str(), 1);
  setenv("XDG_STATE_HOME", (confDir + "/xdg_state").c_str(), 1);
  setenv("XDG_CACHE_HOME", cacheDir.c_str(), 1);
  setenv("MESA_SHADER_CACHE_DIR", (cacheDir + "/mesa").c_str(), 1);
  setenv("MESA_GLSL_CACHE_DIR", (cacheDir + "/mesa").c_str(), 1);
  return baseDir;
}

int DaysInMonth(int y, int m) {
  static const int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || (y % 400 == 0))) return 29;
  return kDays[std::clamp(m - 1, 0, 11)];
}

void ShiftCalendarDays(AppRuntimeState& st, int deltaDays) {
  std::tm tm {};
  tm.tm_year = st.calSelYear - 1900;
  tm.tm_mon = st.calSelMonth - 1;
  tm.tm_mday = st.calSelDay + deltaDays;
  tm.tm_hour = 12;
  std::mktime(&tm);
  st.calSelYear = tm.tm_year + 1900;
  st.calSelMonth = tm.tm_mon + 1;
  st.calSelDay = tm.tm_mday;
  st.calViewYear = st.calSelYear;
  st.calViewMonth = st.calSelMonth;
}

void ShiftCalendarMonths(AppRuntimeState& st, int deltaMonths) {
  int totalM = (st.calViewYear * 12 + (st.calViewMonth - 1)) + deltaMonths;
  st.calViewYear = totalM / 12;
  st.calViewMonth = (totalM % 12) + 1;
  int dim = DaysInMonth(st.calViewYear, st.calViewMonth);
  st.calSelYear = st.calViewYear;
  st.calSelMonth = st.calViewMonth;
  st.calSelDay = std::min(st.calSelDay, dim);
}

void EnsureSettingsFocusVisible(AppRuntimeState& st) {
  RectF b = GetSettingsItemBounds(st.settingsFocusIdx);
  float topRel = b.y - static_cast<float>(st.settingsScrollY);
  float botRel = b.y + b.h - static_cast<float>(st.settingsScrollY);
  if (topRel < 110.f) {
    st.settingsScrollY = std::max(0, static_cast<int>(b.y - 110.f));
  } else if (botRel > 692.f) {
    st.settingsScrollY = static_cast<int>(b.y + b.h - 692.f);
  }
}

int MaxSettingsScroll() {
  RectF last = GetSettingsItemBounds(kSettingsItemCount - 1);
  return std::max(0, static_cast<int>(last.y + last.h - 692.f));
}

void ShowHudToast(AppRuntimeState& st, const std::string& text) {
  st.hudToastText = text;
  st.hudToastTimer = 2.0f;
}

struct RuntimeController {
  AppRuntimeState st;
  SmoothPaletteState smoothPal;
  BackdropStyle prevBackdrop = BackdropStyle::Grid;
  float backdropMix = 1.0f;
  float autoBackdropElapsed = 0.0f;
  float autoPaletteElapsed = 0.0f;
  bool dirtySettings = false;

  AudioEngine audio;

  void WakeHudControls() {
    st.autoControlsVisible = true;
    st.autoControlsTimer = 3.5f;
  }

  void SetBackdrop(BackdropStyle next, bool manual) {
    if (manual) st.settings.autoBackdrop = false;
    if (next != st.settings.backdropStyle) {
      prevBackdrop = st.settings.backdropStyle;
      st.settings.backdropStyle = next;
      backdropMix = 0.0f;
      audio.SyncAmbientMusic(st.settings.buttonSound, st.settings.backdropStyle);
    }
    dirtySettings = true;
  }

  void SetPalette(NeonPalette next, bool manual, float durationSec) {
    if (manual) st.settings.autoPalette = false;
    st.settings.palette = next;
    smoothPal.SetTarget(next, durationSec);
    dirtySettings = true;
  }

  void ApplySettingsEntry(int idx) {
    if (idx >= 0 && idx <= 2) {
      st.settings.hudMode = static_cast<HudVisibilityMode>(idx);
      WakeHudControls();
      if (idx == 0) ShowHudToast(st, "Thanh điều khiển: Luôn hiện");
      else if (idx == 1) ShowHudToast(st, "Thanh điều khiển: Tự động ẩn");
      else ShowHudToast(st, "Thanh điều khiển: Luôn ẩn (nhấn B để hiện lại)");
    } else if (idx >= 3 && idx <= 12) {
      st.settings.clockStyle = static_cast<ClockStyle>(idx - 3);
    } else if (idx >= 13 && idx <= 26) {
      SetBackdrop(static_cast<BackdropStyle>(idx - 13), true);
    } else if (idx == 27) {
      st.settings.autoBackdrop = !st.settings.autoBackdrop;
      autoBackdropElapsed = 0.0f;
    } else if (idx >= 28 && idx <= 45) {
      SetPalette(static_cast<NeonPalette>(idx - 28), true, 0.24f);
    } else if (idx == 46) {
      st.settings.autoPalette = !st.settings.autoPalette;
      autoPaletteElapsed = 0.0f;
    } else if (idx == 47) {
      st.settings.is24Hour = !st.settings.is24Hour;
    } else if (idx == 48) {
      st.settings.showSeconds = !st.settings.showSeconds;
    } else if (idx == 49) {
      st.settings.ecoMode = !st.settings.ecoMode;
    } else if (idx == 50) {
      st.settings.scanlines = !st.settings.scanlines;
    } else if (idx == 51) {
      st.settings.buttonSound = !st.settings.buttonSound;
      audio.SyncAmbientMusic(st.settings.buttonSound, st.settings.backdropStyle);
    } else if (idx == 52) {
      st.settings.xboxLayout = !st.settings.xboxLayout;
    } else if (idx == 53) {
      st.settingsOpen = false;
      st.guideOpen = true;
      st.guideTab = 0;
      st.guideScrollY = 0;
    } else if (idx == 54) {
      st.settingsOpen = false;
      st.guideOpen = true;
      st.guideTab = 1;
      st.guideScrollY = 0;
    }
    dirtySettings = true;
  }

  void AddWorldCatalogCity(int catalogIdx) {
    if (catalogIdx < 0 || catalogIdx >= static_cast<int>(st.worldCatalog.size())) return;
    const auto& cand = st.worldCatalog[catalogIdx];
    bool exists = false;
    for (const auto& c : st.worldCities) {
      if (c.id == cand.id) { exists = true; break; }
    }
    if (!exists && st.worldCities.size() < 6) {
      st.worldCities.push_back(cand);
      st.worldFocusIdx = static_cast<int>(st.worldCities.size()) - 1;
      dirtySettings = true;
      ShowHudToast(st, "Đã thêm: " + cand.name);
      st.worldCatalogModalOpen = false;
      st.worldMapMode = false;
    } else if (exists) {
      ShowHudToast(st, cand.name + " đã có trong danh sách");
    } else {
      ShowHudToast(st, "Tối đa 6 thành phố — xóa bớt bằng [Y]");
    }
  }

  void JumpMapCity(X55Button dir) {
    int cn = static_cast<int>(st.worldCatalog.size());
    if (cn <= 1) return;
    int curIdx = std::clamp(st.worldMapCatalogIdx, 0, cn - 1);
    Vec2 curPos = ProjectWorldMap(st.worldCatalog[curIdx].lng, st.worldCatalog[curIdx].lat);

    float dxDir = 0.f, dyDir = 0.f;
    if (dir == X55Button::Left) dxDir = -1.f;
    else if (dir == X55Button::Right) dxDir = 1.f;
    else if (dir == X55Button::Up) dyDir = -1.f;
    else if (dir == X55Button::Down) dyDir = 1.f;
    else return;

    int bestIdx = -1;
    float bestScore = 1e9f;
    for (int i = 0; i < cn; ++i) {
      if (i == curIdx) continue;
      Vec2 p = ProjectWorldMap(st.worldCatalog[i].lng, st.worldCatalog[i].lat);
      float dx = p.x - curPos.x;
      float dy = p.y - curPos.y;
      float dot = dx * dxDir + dy * dyDir;
      float perp = std::abs(dx * (-dyDir) + dy * dxDir);
      if (dot > 10.0f) {
        float score = dot + perp * 2.1f;
        if (score < bestScore) {
          bestScore = score;
          bestIdx = i;
        }
      }
    }

    if (bestIdx < 0) {
      // Wrap around opposite edge cleanly like WorldClockView.tsx
      float bestEdge = 1e9f;
      for (int i = 0; i < cn; ++i) {
        if (i == curIdx) continue;
        Vec2 p = ProjectWorldMap(st.worldCatalog[i].lng, st.worldCatalog[i].lat);
        float edgeProj = p.x * dxDir + p.y * dyDir;
        if (edgeProj < bestEdge) {
          bestEdge = edgeProj;
          bestIdx = i;
        }
      }
    }
    if (bestIdx >= 0) st.worldMapCatalogIdx = bestIdx;
  }

  void HandleX55Action(X55Button btn, uint64_t nowMs) {
    WakeHudControls();
    if (st.settings.buttonSound) audio.PlayUiTick();

    // 1. Ringing Alarm modal
    if (!st.ringingAlarmId.empty()) {
      if (btn == X55Button::A) {
        st.ringingAlarmId.clear();
        audio.StopAlarm();
      } else if (btn == X55Button::B) {
        // Snooze +5m as new temporary alarm or update existing
        for (auto& a : st.alarms) {
          if (a.id == st.ringingAlarmId) {
            int tot = a.hour * 60 + a.minute + 5;
            a.hour = (tot / 60) % 24;
            a.minute = tot % 60;
            a.enabled = true;
            break;
          }
        }
        st.ringingAlarmId.clear();
        audio.StopAlarm();
        dirtySettings = true;
        ShowHudToast(st, "Đã báo lại sau 5 phút");
      }
      return;
    }

    // 2. Timer finished modal overlay when viewing another tab
    if (st.timerFinished && (st.weatherOpen || st.mode != AppMode::Timer)) {
      if (btn == X55Button::A || btn == X55Button::B) {
        st.timerFinished = false;
        audio.StopAlarm();
      }
      return;
    }

    // 3. Exit Confirmation modal
    if (st.exitConfirmOpen) {
      if (btn == X55Button::Left || btn == X55Button::Right) {
        st.exitBtnFocus = (st.exitBtnFocus == 0) ? 1 : 0;
      } else if (btn == X55Button::A) {
        if (st.exitBtnFocus == 1) st.shouldQuit = true;
        else st.exitConfirmOpen = false;
      } else if (btn == X55Button::B || btn == X55Button::Select || btn == X55Button::Start) {
        st.exitConfirmOpen = false;
      }
      return;
    }

    // 4. Guide + About Modal
    if (st.guideOpen) {
      if (btn == X55Button::Left || btn == X55Button::Right) {
        st.guideTab = (st.guideTab == 0) ? 1 : 0;
        st.guideScrollY = 0;
      } else if (btn == X55Button::Up) {
        st.guideScrollY = std::max(0, st.guideScrollY - 40);
      } else if (btn == X55Button::Down) {
        int maxScroll = (st.guideTab == 0) ? 180 : 0;
        st.guideScrollY = std::min(maxScroll, st.guideScrollY + 40);
      } else if (btn == X55Button::A || btn == X55Button::B || btn == X55Button::Start || btn == X55Button::Select) {
        st.guideOpen = false;
      }
      return;
    }

    // 5. Settings Drawer (2D grid D-Pad parity)
    if (st.settingsOpen) {
      if (btn == X55Button::Up || btn == X55Button::Down ||
          btn == X55Button::Left || btn == X55Button::Right) {
        if (st.settingsFocusIdx >= 47 && st.settingsFocusIdx <= 52 &&
            (btn == X55Button::Left || btn == X55Button::Right)) {
          ApplySettingsEntry(st.settingsFocusIdx);
        } else {
          st.settingsFocusIdx = StepSettingsFocus(st.settingsFocusIdx, btn);
          EnsureSettingsFocusVisible(st);
        }
      } else if (btn == X55Button::A) {
        ApplySettingsEntry(st.settingsFocusIdx);
      } else if (btn == X55Button::B || btn == X55Button::Start) {
        st.settingsOpen = false;
      } else if (btn == X55Button::Select) {
        st.exitConfirmOpen = true;
        st.exitBtnFocus = 1;
      }
      return;
    }

    // 6. Global Shoulder & System buttons
    if (btn == X55Button::Select) {
      st.exitConfirmOpen = true;
      st.exitBtnFocus = 1;
      return;
    }
    if (btn == X55Button::Start) {
      st.settingsOpen = true;
      return;
    }
    if (btn == X55Button::L1 || btn == X55Button::R1) {
      if (st.weatherOpen) st.weatherOpen = false;
      int cnt = static_cast<int>(AppMode::Count);
      int cur = static_cast<int>(st.mode);
      cur = (cur + (btn == X55Button::R1 ? 1 : (cnt - 1))) % cnt;
      st.mode = static_cast<AppMode>(cur);
      return;
    }
    if (btn == X55Button::L2) {
      int cnt = static_cast<int>(BackdropStyle::Count);
      int next = (static_cast<int>(st.settings.backdropStyle) + 1) % cnt;
      SetBackdrop(static_cast<BackdropStyle>(next), true);
      ShowHudToast(st, std::string("Phông nền: ") + GetBackdropMeta(st.settings.backdropStyle).label);
      return;
    }
    if (btn == X55Button::R2) {
      int cnt = static_cast<int>(NeonPalette::Count);
      int next = (static_cast<int>(st.settings.palette) + 1) % cnt;
      SetPalette(static_cast<NeonPalette>(next), true, 0.24f);
      ShowHudToast(st, std::string("Bảng màu: ") + GetPaletteTheme(st.settings.palette).name);
      return;
    }

    // 7. Weather overlay
    if (st.weatherOpen) {
      auto presets = PresetWeatherCities();
      if (st.weatherCityPickerOpen) {
        int n = static_cast<int>(presets.size());
        if (btn == X55Button::Up) st.weatherCityFocusIdx = (st.weatherCityFocusIdx - 1 + n) % n;
        else if (btn == X55Button::Down) st.weatherCityFocusIdx = (st.weatherCityFocusIdx + 1) % n;
        else if (btn == X55Button::A) {
          st.weatherLoc = presets[st.weatherCityFocusIdx];
          st.weatherCityPickerOpen = false;
          st.weatherClient.RequestFetch(st.weatherLoc);
          dirtySettings = true;
        } else if (btn == X55Button::B || btn == X55Button::X) {
          st.weatherCityPickerOpen = false;
        }
      } else {
        if (btn == X55Button::B || btn == X55Button::Down) {
          st.weatherOpen = false;
        } else if (btn == X55Button::X) {
          st.weatherCityPickerOpen = true;
        } else if (btn == X55Button::Y) {
          st.weatherClient.RequestFetch(st.weatherLoc);
          ShowHudToast(st, "Đang làm mới thời tiết...");
        }
      }
      return;
    }

    // 8. Mode-specific actions
    switch (st.mode) {
      case AppMode::Clock: {
        if (btn == X55Button::Left || btn == X55Button::Right) {
          int cnt = static_cast<int>(ClockStyle::Count);
          int cur = static_cast<int>(st.settings.clockStyle);
          cur = (cur + (btn == X55Button::Right ? 1 : (cnt - 1))) % cnt;
          st.settings.clockStyle = static_cast<ClockStyle>(cur);
          dirtySettings = true;
        } else if (btn == X55Button::Up) {
          st.weatherOpen = true;
          st.weatherCityPickerOpen = false;
          if (!st.weatherClient.CurrentData().valid && !st.weatherClient.IsLoading()) {
            st.weatherClient.RequestFetch(st.weatherLoc);
          }
        } else if (btn == X55Button::Down) {
          st.guideOpen = true;
          st.guideTab = 0;
          st.guideScrollY = 0;
        } else if (btn == X55Button::X) {
          st.settings.is24Hour = !st.settings.is24Hour;
          dirtySettings = true;
          ShowHudToast(st, st.settings.is24Hour ? "Định dạng 24H" : "Định dạng 12H (AM/PM)");
        } else if (btn == X55Button::B) {
          int next = (static_cast<int>(st.settings.hudMode) + 1) % static_cast<int>(HudVisibilityMode::Count);
          st.settings.hudMode = static_cast<HudVisibilityMode>(next);
          dirtySettings = true;
          if (st.settings.hudMode == HudVisibilityMode::Always) ShowHudToast(st, "Thanh điều khiển: Luôn hiện");
          else if (st.settings.hudMode == HudVisibilityMode::Auto) ShowHudToast(st, "Thanh điều khiển: Tự động ẩn sau 3.5s");
          else ShowHudToast(st, "Thanh điều khiển: Luôn ẩn (nhấn B để hiện lại)");
        } else if (btn == X55Button::A) {
          st.settings.buttonSound = !st.settings.buttonSound;
          audio.SyncAmbientMusic(st.settings.buttonSound, st.settings.backdropStyle);
          dirtySettings = true;
          ShowHudToast(st, st.settings.buttonSound ? "Đã bật nhạc nền & âm phím" : "Đã tắt âm thanh");
        } else if (btn == X55Button::Y) {
          st.settings.ecoMode = !st.settings.ecoMode;
          dirtySettings = true;
          ShowHudToast(st, st.settings.ecoMode ? "Chế độ Tiết kiệm pin (Eco): BẬT" : "Chế độ Eco: TẮT");
        }
        break;
      }

      case AppMode::Calendar: {
        if (btn == X55Button::Left) ShiftCalendarDays(st, -1);
        else if (btn == X55Button::Right) ShiftCalendarDays(st, 1);
        else if (btn == X55Button::Up) ShiftCalendarDays(st, -7);
        else if (btn == X55Button::Down) ShiftCalendarDays(st, 7);
        else if (btn == X55Button::X) ShiftCalendarMonths(st, 1);
        else if (btn == X55Button::Y) {
          std::time_t t = std::time(nullptr);
          std::tm tmNow {};
          localtime_r(&t, &tmNow);
          st.calViewYear = st.calSelYear = tmNow.tm_year + 1900;
          st.calViewMonth = st.calSelMonth = tmNow.tm_mon + 1;
          st.calSelDay = tmNow.tm_mday;
        } else if (btn == X55Button::B) {
          st.mode = AppMode::Clock;
        }
        break;
      }

      case AppMode::Stopwatch: {
        if (btn == X55Button::A) {
          if (st.swRunning) {
            st.swAccumMs += (nowMs - st.swStartMs);
            st.swRunning = false;
          } else {
            st.swStartMs = nowMs;
            st.swRunning = true;
          }
        } else if (btn == X55Button::X) {
          uint64_t total = st.swAccumMs + (st.swRunning ? (nowMs - st.swStartMs) : 0);
          if (total > 0) {
            uint64_t prevTotal = st.swLaps.empty() ? 0 : st.swLaps.front().totalMs;
            LapRecord rec;
            rec.index = static_cast<int>(st.swLaps.size()) + 1;
            rec.totalMs = total;
            rec.lapMs = (total >= prevTotal) ? (total - prevTotal) : total;
            st.swLaps.insert(st.swLaps.begin(), rec);
            st.swLapScroll = 0;
          }
        } else if (btn == X55Button::Y) {
          st.swRunning = false;
          st.swAccumMs = 0;
          st.swStartMs = 0;
          st.swLaps.clear();
          st.swLapScroll = 0;
        } else if (btn == X55Button::Up) {
          st.swLapScroll = std::max(0, st.swLapScroll - 1);
        } else if (btn == X55Button::Down) {
          int maxScroll = std::max(0, static_cast<int>(st.swLaps.size()) - 5);
          st.swLapScroll = std::min(maxScroll, st.swLapScroll + 1);
        } else if (btn == X55Button::B) {
          st.mode = AppMode::Clock;
        }
        break;
      }

      case AppMode::Timer: {
        if (st.timerSoundModalOpen) {
          int cnt = static_cast<int>(AlarmSoundId::Count);
          if (btn == X55Button::Up) st.timerSoundFocus = (st.timerSoundFocus - 1 + cnt) % cnt;
          else if (btn == X55Button::Down) st.timerSoundFocus = (st.timerSoundFocus + 1) % cnt;
          else if (btn == X55Button::A) {
            st.timerSound = static_cast<AlarmSoundId>(st.timerSoundFocus);
            audio.PlayAlarmPreview(st.timerSound);
            dirtySettings = true;
          } else if (btn == X55Button::B || btn == X55Button::X) {
            st.timerSoundModalOpen = false;
          }
        } else {
          if (btn == X55Button::A) {
            if (st.timerFinished) {
              st.timerFinished = false;
              audio.StopAlarm();
              st.timerRemainSec = st.timerTotalSec;
            } else {
              st.timerRunning = !st.timerRunning;
              if (st.timerRunning) st.timerLastTickSec = static_cast<double>(nowMs) / 1000.0;
            }
          } else if (btn == X55Button::Y) {
            st.timerRunning = false;
            st.timerFinished = false;
            audio.StopAlarm();
            st.timerRemainSec = st.timerTotalSec;
          } else if (btn == X55Button::X) {
            st.timerSoundModalOpen = true;
            st.timerSoundFocus = static_cast<int>(st.timerSound);
          } else if (!st.timerRunning && !st.timerFinished &&
                     (btn == X55Button::Up || btn == X55Button::Down || btn == X55Button::Left || btn == X55Button::Right)) {
            int delta = 0;
            if (btn == X55Button::Up) delta = 60;
            else if (btn == X55Button::Down) delta = -60;
            else if (btn == X55Button::Right) delta = 10;
            else if (btn == X55Button::Left) delta = -10;
            st.timerTotalSec = std::clamp(st.timerTotalSec + delta, 10, 5940);
            st.timerRemainSec = st.timerTotalSec;
            dirtySettings = true;
          } else if (btn == X55Button::B) {
            st.mode = AppMode::Clock;
          }
        }
        break;
      }

      case AppMode::Alarms: {
        if (st.alarmModalOpen) {
          if (btn == X55Button::Up) {
            st.newAlarmRow = (st.newAlarmRow - 1 + 6) % 6;
          } else if (btn == X55Button::Down) {
            st.newAlarmRow = (st.newAlarmRow + 1) % 6;
          } else if (btn == X55Button::Left || btn == X55Button::Right) {
            int dir = (btn == X55Button::Right) ? 1 : -1;
            if (st.newAlarmRow == 0) st.newAlarmHour = (st.newAlarmHour + dir + 24) % 24;
            else if (st.newAlarmRow == 1) st.newAlarmMin = (st.newAlarmMin + dir + 60) % 60;
            else if (st.newAlarmRow == 2) st.newAlarmLabelIdx = (st.newAlarmLabelIdx + dir + 6) % 6;
            else if (st.newAlarmRow == 3) st.newAlarmDayFocus = (st.newAlarmDayFocus + dir + 7) % 7;
            else if (st.newAlarmRow == 4) {
              int cnt = static_cast<int>(AlarmSoundId::Count);
              st.newAlarmSound = static_cast<AlarmSoundId>((static_cast<int>(st.newAlarmSound) + dir + cnt) % cnt);
              audio.PlayAlarmPreview(st.newAlarmSound);
            } else if (st.newAlarmRow == 5) {
              st.newAlarmBtnFocus = (st.newAlarmBtnFocus == 0) ? 1 : 0;
            }
          } else if (btn == X55Button::A) {
            if (st.newAlarmRow == 3) {
              st.newAlarmDays[st.newAlarmDayFocus] = !st.newAlarmDays[st.newAlarmDayFocus];
            } else if (st.newAlarmRow == 4) {
              audio.PlayAlarmPreview(st.newAlarmSound);
            } else if (st.newAlarmRow == 5 && st.newAlarmBtnFocus == 1) {
              st.alarmModalOpen = false;
            } else if (st.newAlarmRow == 5) {
              static const char* kLabels[6] = {
                  "Thức dậy", "Chào buổi sáng", "Nghỉ ngơi", "Giờ chơi retro", "Uống nước", "Họp / Việc"
              };
              AlarmItem item;
              char idBuf[32];
              std::snprintf(idBuf, sizeof(idBuf), "alarm-%llu", (unsigned long long)nowMs);
              item.id = idBuf;
              item.hour = st.newAlarmHour;
              item.minute = st.newAlarmMin;
              item.label = kLabels[st.newAlarmLabelIdx];
              item.enabled = true;
              for (int d = 0; d < 7; ++d) item.days[d] = st.newAlarmDays[d];
              item.sound = st.newAlarmSound;
              st.alarms.push_back(item);
              st.alarmFocusIdx = static_cast<int>(st.alarms.size()) - 1;
              st.alarmModalOpen = false;
              dirtySettings = true;
            }
          } else if (btn == X55Button::B) {
            st.alarmModalOpen = false;
          }
        } else {
          int n = static_cast<int>(st.alarms.size());
          if (btn == X55Button::X) {
            st.alarmModalOpen = true;
            st.newAlarmRow = 0;
            st.newAlarmBtnFocus = 0;
          } else if (btn == X55Button::B) {
            st.mode = AppMode::Clock;
          } else if (n > 0) {
            if (btn == X55Button::Up) st.alarmFocusIdx = (st.alarmFocusIdx - 1 + n) % n;
            else if (btn == X55Button::Down) st.alarmFocusIdx = (st.alarmFocusIdx + 1) % n;
            else if (btn == X55Button::Left) st.alarmActionFocus = (st.alarmActionFocus + 2) % 3;
            else if (btn == X55Button::Right) st.alarmActionFocus = (st.alarmActionFocus + 1) % 3;
            else if (btn == X55Button::A) {
              int idx = std::clamp(st.alarmFocusIdx, 0, n - 1);
              if (st.alarmActionFocus == 0) {
                audio.PlayAlarmPreview(st.alarms[idx].sound);
              } else if (st.alarmActionFocus == 1) {
                st.alarms[idx].enabled = !st.alarms[idx].enabled;
                dirtySettings = true;
              } else if (st.alarmActionFocus == 2) {
                st.alarms.erase(st.alarms.begin() + idx);
                if (st.alarms.empty()) st.alarmFocusIdx = 0;
                else st.alarmFocusIdx = std::min(idx, static_cast<int>(st.alarms.size()) - 1);
                dirtySettings = true;
              }
            } else if (btn == X55Button::Y) {
              int idx = std::clamp(st.alarmFocusIdx, 0, n - 1);
              st.alarms.erase(st.alarms.begin() + idx);
              if (st.alarms.empty()) st.alarmFocusIdx = 0;
              else st.alarmFocusIdx = std::min(idx, static_cast<int>(st.alarms.size()) - 1);
              dirtySettings = true;
            }
          }
        }
        break;
      }

      case AppMode::World: {
        if (st.worldMapMode) {
          if (st.worldCatalogModalOpen) {
            auto indices = GetFilteredWorldCatalogIndices(st);
            int fn = static_cast<int>(indices.size());
            if (btn == X55Button::Left) {
              st.worldRegionTab = (st.worldRegionTab + 5) % 6;
              st.worldCatalogFocusIdx = 0;
            } else if (btn == X55Button::Right) {
              st.worldRegionTab = (st.worldRegionTab + 1) % 6;
              st.worldCatalogFocusIdx = 0;
            } else if (btn == X55Button::Up && fn > 0) {
              st.worldCatalogFocusIdx = (st.worldCatalogFocusIdx - 1 + fn) % fn;
            } else if (btn == X55Button::Down && fn > 0) {
              st.worldCatalogFocusIdx = (st.worldCatalogFocusIdx + 1) % fn;
            } else if (btn == X55Button::A && fn > 0) {
              int focus = std::clamp(st.worldCatalogFocusIdx, 0, fn - 1);
              AddWorldCatalogCity(indices[focus]);
            } else if (btn == X55Button::B || btn == X55Button::X) {
              st.worldCatalogModalOpen = false;
            }
          } else {
            if (btn == X55Button::Left || btn == X55Button::Right ||
                btn == X55Button::Up || btn == X55Button::Down) {
              JumpMapCity(btn);
            } else if (btn == X55Button::X) {
              st.worldCatalogModalOpen = true;
              st.worldCatalogFocusIdx = 0;
            } else if (btn == X55Button::A) {
              AddWorldCatalogCity(st.worldMapCatalogIdx);
            } else if (btn == X55Button::B) {
              st.worldMapMode = false;
            }
          }
        } else {
          int wn = static_cast<int>(st.worldCities.size());
          if (btn == X55Button::X) {
            st.worldMapMode = true;
            st.worldCatalogModalOpen = false;
            // Focus first unadded city in catalog by default
            for (int i = 0; i < static_cast<int>(st.worldCatalog.size()); ++i) {
              bool exists = false;
              for (const auto& c : st.worldCities) {
                if (c.id == st.worldCatalog[i].id) { exists = true; break; }
              }
              if (!exists) { st.worldMapCatalogIdx = i; break; }
            }
          } else if (btn == X55Button::B) {
            st.mode = AppMode::Clock;
          } else if (wn > 0) {
            if (btn == X55Button::Left) st.worldFocusIdx = (st.worldFocusIdx - 1 + wn) % wn;
            else if (btn == X55Button::Right) st.worldFocusIdx = (st.worldFocusIdx + 1) % wn;
            else if (btn == X55Button::Up) st.worldFocusIdx = (st.worldFocusIdx >= 3) ? (st.worldFocusIdx - 3) : std::max(0, wn - 1);
            else if (btn == X55Button::Down) st.worldFocusIdx = (st.worldFocusIdx + 3 < wn) ? (st.worldFocusIdx + 3) : 0;
            else if (btn == X55Button::Y && wn > 1) {
              int idx = std::clamp(st.worldFocusIdx, 0, wn - 1);
              st.worldCities.erase(st.worldCities.begin() + idx);
              st.worldFocusIdx = std::min(idx, static_cast<int>(st.worldCities.size()) - 1);
              dirtySettings = true;
            }
          }
        }
        break;
      }

      default:
        break;
    }
  }

  // Unified pointer/touch handler in logical 1280x720 coordinates (1:1 with views.cpp)
  void HandlePointerTap(UiRenderer& ui, float px, float py, uint64_t nowMs) {
    WakeHudControls();
    if (st.settings.buttonSound) audio.PlayUiTick();

    if (!st.ringingAlarmId.empty()) {
      if (RectF{446.f, 434.f, 184.f, 44.f}.Contains(px, py)) HandleX55Action(X55Button::B, nowMs);
      else if (RectF{650.f, 434.f, 184.f, 44.f}.Contains(px, py)) HandleX55Action(X55Button::A, nowMs);
      return;
    }

    if (st.timerFinished && (st.weatherOpen || st.mode != AppMode::Timer)) {
      if (RectF{505.f, 404.f, 270.f, 44.f}.Contains(px, py)) {
        st.timerFinished = false;
        audio.StopAlarm();
      }
      return;
    }

    if (st.exitConfirmOpen) {
      if (RectF{468.f, 404.f, 162.f, 44.f}.Contains(px, py)) {
        st.exitBtnFocus = 0;
        HandleX55Action(X55Button::A, nowMs);
      } else if (RectF{650.f, 404.f, 162.f, 44.f}.Contains(px, py)) {
        st.exitBtnFocus = 1;
        HandleX55Action(X55Button::A, nowMs);
      } else if (!RectF{435.f, 232.f, 410.f, 256.f}.Contains(px, py)) {
        st.exitConfirmOpen = false;
      }
      return;
    }

    if (st.guideOpen) {
      if (RectF{1002.f, 80.f, 34.f, 34.f}.Contains(px, py) ||
          RectF{928.f, 616.f, 96.f, 34.f}.Contains(px, py) ||
          !RectF{230.f, 58.f, 820.f, 604.f}.Contains(px, py)) {
        st.guideOpen = false;
      } else if (RectF{258.f, 128.f, 137.f, 36.f}.Contains(px, py)) {
        st.guideTab = 0;
        st.guideScrollY = 0;
      } else if (RectF{396.f, 128.f, 138.f, 36.f}.Contains(px, py)) {
        st.guideTab = 1;
        st.guideScrollY = 0;
      }
      return;
    }

    if (st.settingsOpen) {
      if (px < 812.f || RectF{1224.f, 18.f, 34.f, 34.f}.Contains(px, py)) {
        st.settingsOpen = false;
      } else if (py >= 78.f) {
        for (int i = 0; i < kSettingsItemCount; ++i) {
          RectF b = GetSettingsItemBounds(i);
          b.y -= static_cast<float>(st.settingsScrollY);
          if (b.Contains(px, py)) {
            st.settingsFocusIdx = i;
            ApplySettingsEntry(i);
            break;
          }
        }
      }
      return;
    }

    bool hideAll = (st.settings.hudMode == HudVisibilityMode::Hidden);
    bool showSec = !hideAll && (st.settings.hudMode == HudVisibilityMode::Always || st.autoControlsVisible);

    // Top-right HUD chips (mirror RenderHeaderAndDock right-to-left)
    if (showSec && py >= 14.f && py <= 52.f) {
      float rx = 1260.f;
      rx -= 38.f;
      if (RectF{rx, 14.f, 38.f, 38.f}.Contains(px, py)) {
        st.settingsOpen = true;
        return;
      }
      rx -= 7.f;

      auto hitChip = [&](bool hasIcon, const std::string& label) -> bool {
        float cw = ui.MeasureText(label, 12, FontFamily::Bold) + (hasIcon ? 40.f : 24.f);
        rx -= cw;
        bool hit = RectF{rx, 14.f, cw, 38.f}.Contains(px, py);
        rx -= 7.f;
        return hit;
      };

      if (hitChip(true, st.settings.buttonSound ? "Nhạc" : "Tắt âm")) {
        st.settings.buttonSound = !st.settings.buttonSound;
        audio.SyncAmbientMusic(st.settings.buttonSound, st.settings.backdropStyle);
        dirtySettings = true;
        return;
      }
      if (hitChip(true, "Eco")) {
        st.settings.ecoMode = !st.settings.ecoMode;
        dirtySettings = true;
        return;
      }
      if (hitChip(false, st.settings.is24Hour ? "24H" : "12H")) {
        st.settings.is24Hour = !st.settings.is24Hour;
        dirtySettings = true;
        return;
      }
      std::string palLbl = st.settings.autoPalette
                               ? (std::string("Tự động · ") + GetPaletteTheme(st.settings.palette).name)
                               : std::string(GetPaletteTheme(st.settings.palette).name);
      if (hitChip(true, palLbl)) {
        HandleX55Action(X55Button::R2, nowMs);
        return;
      }
      std::string bgMeta = GetBackdropMeta(st.settings.backdropStyle).label;
      std::string bgLbl = st.settings.autoBackdrop ? ("Tự động · " + bgMeta) : bgMeta;
      if (hitChip(true, bgLbl)) {
        HandleX55Action(X55Button::L2, nowMs);
        return;
      }
    }

    // Top-left Weather trigger
    if (!st.weatherOpen && !hideAll && px <= 280.f && py <= 58.f) {
      st.weatherOpen = true;
      st.weatherCityPickerOpen = false;
      if (!st.weatherClient.CurrentData().valid && !st.weatherClient.IsLoading()) {
        st.weatherClient.RequestFetch(st.weatherLoc);
      }
      return;
    }

    // Clock Styles strip above dock
    if (!st.weatherOpen && st.mode == AppMode::Clock && showSec && py >= 619.f && py <= 644.f) {
      float totalW = 0.f;
      float widths[10];
      for (int i = 0; i < static_cast<int>(ClockStyle::Count); ++i) {
        widths[i] = ui.MeasureText(GetClockStyleMeta(static_cast<ClockStyle>(i)).shortLabel, 12, FontFamily::Bold) + 20.f;
        totalW += widths[i] + 6.f;
      }
      totalW -= 6.f;
      float sx = 640.f - totalW * 0.5f;
      for (int i = 0; i < static_cast<int>(ClockStyle::Count); ++i) {
        if (px >= sx && px <= sx + widths[i]) {
          st.settings.clockStyle = static_cast<ClockStyle>(i);
          dirtySettings = true;
          return;
        }
        sx += widths[i] + 6.f;
      }
    }

    // Bottom Dock mode switching (dockX=280, w=720, y=653..702)
    if (!hideAll && py >= 653.f && py <= 702.f) {
      float dockX = 280.f;
      float btnW = (720.f - 18.f) / 6.0f;
      if (px >= dockX + 9.f && px <= dockX + 711.f) {
        int idx = std::clamp(static_cast<int>((px - (dockX + 9.f)) / btnW), 0, 5);
        st.weatherOpen = false;
        st.mode = static_cast<AppMode>(idx);
        return;
      }
    }

    // Weather view taps
    if (st.weatherOpen) {
      if (st.weatherCityPickerOpen) {
        if (RectF{830.f, 165.f, 34.f, 34.f}.Contains(px, py) ||
            !RectF{405.f, 145.f, 470.f, 420.f}.Contains(px, py)) {
          st.weatherCityPickerOpen = false;
          return;
        }
        auto presets = PresetWeatherCities();
        for (int i = 0; i < static_cast<int>(presets.size()); ++i) {
          if (RectF{430.f, 216.f + i * 52.f, 420.f, 44.f}.Contains(px, py)) {
            st.weatherCityFocusIdx = i;
            HandleX55Action(X55Button::A, nowMs);
            return;
          }
        }
      } else {
        if (RectF{54.f, 64.f, 146.f, 38.f}.Contains(px, py)) st.weatherOpen = false;
        else if (RectF{956.f, 64.f, 136.f, 38.f}.Contains(px, py)) HandleX55Action(X55Button::Y, nowMs);
        else if (RectF{1102.f, 64.f, 124.f, 38.f}.Contains(px, py)) HandleX55Action(X55Button::X, nowMs);
      }
      return;
    }

    // Mode-specific taps
    if (st.mode == AppMode::Calendar) {
      if (RectF{828.f, 67.f, 122.f, 32.f}.Contains(px, py)) {
        HandleX55Action(X55Button::Y, nowMs);
      } else if (RectF{630.f, 127.f, 34.f, 34.f}.Contains(px, py)) {
        ShiftCalendarMonths(st, -1);
      } else if (RectF{670.f, 127.f, 34.f, 34.f}.Contains(px, py)) {
        ShiftCalendarMonths(st, 1);
      } else if (px >= 76.f && px <= 76.f + 7.f * 89.f && py >= 198.f && py <= 198.f + 6.f * 62.f) {
        int c = std::clamp(static_cast<int>((px - 76.f) / 89.f), 0, 6);
        int r = std::clamp(static_cast<int>((py - 198.f) / 62.f), 0, 5);
        int cellIdx = r * 7 + c;
        // Calculate exact date at cellIdx
        static const int kT[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
        int yy = st.calViewYear - (st.calViewMonth < 3 ? 1 : 0);
        int sun0 = (yy + yy / 4 - yy / 100 + yy / 400 + kT[st.calViewMonth - 1] + 1) % 7;
        int firstOffset = (sun0 + 6) % 7;
        int daysCurr = DaysInMonth(st.calViewYear, st.calViewMonth);
        int prevM = (st.calViewMonth == 1) ? 12 : st.calViewMonth - 1;
        int prevY = (st.calViewMonth == 1) ? st.calViewYear - 1 : st.calViewYear;
        int daysPrev = DaysInMonth(prevY, prevM);
        if (cellIdx < firstOffset) {
          st.calSelDay = daysPrev - (firstOffset - 1 - cellIdx);
          st.calSelMonth = st.calViewMonth = prevM;
          st.calSelYear = st.calViewYear = prevY;
        } else if (cellIdx >= firstOffset + daysCurr) {
          st.calSelDay = cellIdx - (firstOffset + daysCurr) + 1;
          st.calSelMonth = st.calViewMonth = (st.calViewMonth == 12) ? 1 : st.calViewMonth + 1;
          st.calSelYear = st.calViewYear = (st.calViewMonth == 1) ? st.calViewYear + 1 : st.calViewYear;
        } else {
          st.calSelDay = cellIdx - firstOffset + 1;
          st.calSelMonth = st.calViewMonth;
          st.calSelYear = st.calViewYear;
        }
      }
    } else if (st.mode == AppMode::Stopwatch) {
      float btnY = st.swLaps.empty() ? 356.f : 276.f;
      if (RectF{308.f, btnY, 212.f, 48.f}.Contains(px, py)) HandleX55Action(X55Button::A, nowMs);
      else if (RectF{536.f, btnY, 196.f, 48.f}.Contains(px, py)) HandleX55Action(X55Button::X, nowMs);
      else if (RectF{748.f, btnY, 196.f, 48.f}.Contains(px, py)) HandleX55Action(X55Button::Y, nowMs);
    } else if (st.mode == AppMode::Timer) {
      if (st.timerSoundModalOpen) {
        if (RectF{850.f, 152.f, 36.f, 36.f}.Contains(px, py) ||
            RectF{768.f, 524.f, 108.f, 38.f}.Contains(px, py) ||
            !RectF{380.f, 135.f, 520.f, 446.f}.Contains(px, py)) {
          st.timerSoundModalOpen = false;
          return;
        }
        for (int i = 0; i < static_cast<int>(AlarmSoundId::Count); ++i) {
          if (RectF{404.f, 200.f + i * 62.f, 472.f, 54.f}.Contains(px, py)) {
            st.timerSoundFocus = i;
            HandleX55Action(X55Button::A, nowMs);
            return;
          }
        }
      } else {
        if (!st.timerRunning && !st.timerFinished) {
          if (RectF{385.f - 52.f - 20.f, 345.f - 66.f - 20.f, 40.f, 40.f}.Contains(px, py)) {
            HandleX55Action(X55Button::Up, nowMs);
            return;
          }
          if (RectF{385.f + 52.f - 20.f, 345.f - 66.f - 20.f, 40.f, 40.f}.Contains(px, py)) {
            HandleX55Action(X55Button::Right, nowMs);
            return;
          }
          if (RectF{385.f - 52.f - 20.f, 345.f + 64.f - 20.f, 40.f, 40.f}.Contains(px, py)) {
            HandleX55Action(X55Button::Down, nowMs);
            return;
          }
          if (RectF{385.f + 52.f - 20.f, 345.f + 64.f - 20.f, 40.f, 40.f}.Contains(px, py)) {
            HandleX55Action(X55Button::Left, nowMs);
            return;
          }
        }
        static const int kPresetSecs[4] = {60, 300, 600, 1500};
        for (int i = 0; i < 4; ++i) {
          float bx = 610.f + (i % 2) * 230.f;
          float by = 258.f + (i / 2) * 56.f;
          if (RectF{bx, by, 218.f, 46.f}.Contains(px, py)) {
            st.timerRunning = false;
            st.timerFinished = false;
            audio.StopAlarm();
            st.timerTotalSec = st.timerRemainSec = kPresetSecs[i];
            dirtySettings = true;
            return;
          }
        }
        if (RectF{610.f, 376.f, 282.f, 48.f}.Contains(px, py)) HandleX55Action(X55Button::A, nowMs);
        else if (RectF{904.f, 376.f, 154.f, 48.f}.Contains(px, py)) HandleX55Action(X55Button::Y, nowMs);
        else if (RectF{610.f, 438.f, 392.f, 46.f}.Contains(px, py)) HandleX55Action(X55Button::X, nowMs);
        else if (RectF{1012.f, 438.f, 46.f, 46.f}.Contains(px, py)) audio.PlayAlarmPreview(st.timerSound);
      }
    } else if (st.mode == AppMode::Alarms) {
      if (st.alarmModalOpen) {
        if (RectF{890.f, 94.f, 34.f, 34.f}.Contains(px, py) ||
            RectF{640.f, 562.f, 100.f, 42.f}.Contains(px, py) ||
            !RectF{340.f, 76.f, 600.f, 554.f}.Contains(px, py)) {
          st.alarmModalOpen = false;
        } else if (RectF{368.f, 164.f, 125.f, 48.f}.Contains(px, py)) {
          st.newAlarmRow = 0;
          st.newAlarmHour = (st.newAlarmHour + (px < 430.f ? 23 : 1)) % 24;
        } else if (RectF{503.f, 164.f, 125.f, 48.f}.Contains(px, py)) {
          st.newAlarmRow = 1;
          st.newAlarmMin = (st.newAlarmMin + (px < 565.f ? 59 : 1)) % 60;
        } else if (RectF{650.f, 164.f, 262.f, 48.f}.Contains(px, py)) {
          st.newAlarmRow = 2;
          st.newAlarmLabelIdx = (st.newAlarmLabelIdx + (px < 781.f ? 5 : 1)) % 6;
        } else if (py >= 248.f && py <= 286.f) {
          for (int d = 0; d < 7; ++d) {
            if (RectF{368.f + d * 78.f, 248.f, 70.f, 38.f}.Contains(px, py)) {
              st.newAlarmRow = 3;
              st.newAlarmDayFocus = d;
              st.newAlarmDays[d] = !st.newAlarmDays[d];
              break;
            }
          }
        } else if (py >= 322.f && py <= 542.f) {
          for (int i = 0; i < static_cast<int>(AlarmSoundId::Count); ++i) {
            if (RectF{368.f, 322.f + i * 44.f, 544.f, 38.f}.Contains(px, py)) {
              st.newAlarmRow = 4;
              st.newAlarmSound = static_cast<AlarmSoundId>(i);
              audio.PlayAlarmPreview(st.newAlarmSound);
              break;
            }
          }
        } else if (RectF{752.f, 562.f, 160.f, 42.f}.Contains(px, py)) {
          st.newAlarmRow = 5;
          st.newAlarmBtnFocus = 0;
          HandleX55Action(X55Button::A, nowMs);
        }
      } else {
        if (RectF{1002.f, 88.f, 204.f, 44.f}.Contains(px, py)) {
          HandleX55Action(X55Button::X, nowMs);
          return;
        }
        for (int i = 0; i < static_cast<int>(st.alarms.size()) && i < 6; ++i) {
          float cx = 74.f + (i % 2) * 576.f;
          float cy = 172.f + (i / 2) * 126.f;
          if (RectF{cx, cy, 556.f, 112.f}.Contains(px, py)) {
            st.alarmFocusIdx = i;
            if (RectF{cx + 382.f, cy + 36.f, 40.f, 40.f}.Contains(px, py)) {
              st.alarmActionFocus = 0;
              HandleX55Action(X55Button::A, nowMs);
            } else if (RectF{cx + 429.f, cy + 39.f, 54.f, 34.f}.Contains(px, py)) {
              st.alarmActionFocus = 1;
              HandleX55Action(X55Button::A, nowMs);
            } else if (RectF{cx + 492.f, cy + 36.f, 40.f, 40.f}.Contains(px, py)) {
              st.alarmActionFocus = 2;
              HandleX55Action(X55Button::A, nowMs);
            }
            return;
          }
        }
      }
    } else if (st.mode == AppMode::World) {
      if (st.worldMapMode) {
        if (st.worldCatalogModalOpen) {
          if (RectF{940.f, 112.f, 36.f, 36.f}.Contains(px, py) ||
              !RectF{290.f, 96.f, 700.f, 514.f}.Contains(px, py)) {
            st.worldCatalogModalOpen = false;
            return;
          }
          if (py >= 158.f && py <= 190.f) {
            static const char* kRegLabels[6] = {"Tất cả", "Châu Á", "Châu Âu", "Châu Phi", "Châu Mỹ", "Đại Dương"};
            float tx = 314.f;
            for (int r = 0; r < 6; ++r) {
              float tw = ui.MeasureText(kRegLabels[r], 12, FontFamily::Bold) + 22.f;
              if (px >= tx && px <= tx + tw) {
                st.worldRegionTab = r;
                st.worldCatalogFocusIdx = 0;
                return;
              }
              tx += tw + 8.f;
            }
          }
          auto indices = GetFilteredWorldCatalogIndices(st);
          if (!indices.empty()) {
            int focus = std::clamp(st.worldCatalogFocusIdx, 0, static_cast<int>(indices.size()) - 1);
            int maxVis = 7;
            int start = std::clamp(focus - 3, 0, std::max(0, static_cast<int>(indices.size()) - maxVis));
            for (int row = 0; row < maxVis && (start + row) < static_cast<int>(indices.size()); ++row) {
              if (RectF{314.f, 204.f + row * 52.f, 652.f, 44.f}.Contains(px, py)) {
                AddWorldCatalogCity(indices[start + row]);
                return;
              }
            }
          }
        } else {
          if (RectF{36.f, 68.f, 168.f, 38.f}.Contains(px, py)) {
            st.worldMapMode = false;
          } else if (RectF{1056.f, 68.f, 188.f, 38.f}.Contains(px, py)) {
            st.worldCatalogModalOpen = true;
            st.worldCatalogFocusIdx = 0;
          } else if (RectF{290.f + 700.f - 148.f, 548.f + 12.f, 134.f, 40.f}.Contains(px, py)) {
            AddWorldCatalogCity(st.worldMapCatalogIdx);
          } else {
            // Check nearest city pin within 26px
            int bestIdx = -1;
            float bestD2 = 26.f * 26.f;
            for (int i = 0; i < static_cast<int>(st.worldCatalog.size()); ++i) {
              Vec2 pos = ProjectWorldMap(st.worldCatalog[i].lng, st.worldCatalog[i].lat);
              float dx = px - pos.x, dy = py - pos.y;
              float d2 = dx * dx + dy * dy;
              if (d2 < bestD2) { bestD2 = d2; bestIdx = i; }
            }
            if (bestIdx >= 0) st.worldMapCatalogIdx = bestIdx;
          }
        }
      } else {
        if (RectF{1014.f, 88.f, 206.f, 44.f}.Contains(px, py)) {
          HandleX55Action(X55Button::X, nowMs);
          return;
        }
        int wn = static_cast<int>(st.worldCities.size());
        for (int i = 0; i < wn && i < 6; ++i) {
          float cx = 60.f + (i % 3) * 392.f;
          float cy = 172.f + (i / 3) * 184.f;
          if (RectF{cx, cy, 376.f, 166.f}.Contains(px, py)) {
            st.worldFocusIdx = i;
            if (wn > 1 && RectF{cx + 328.f, cy + 16.f, 34.f, 34.f}.Contains(px, py)) {
              HandleX55Action(X55Button::Y, nowMs);
            }
            return;
          }
        }
      }
    }
  }
};

X55Button MapControllerButton(SDL_GameControllerButton b, bool xboxLayout) {
  switch (b) {
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return X55Button::Up;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return X55Button::Down;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return X55Button::Left;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return X55Button::Right;
    case SDL_CONTROLLER_BUTTON_A: return xboxLayout ? X55Button::B : X55Button::A;
    case SDL_CONTROLLER_BUTTON_B: return xboxLayout ? X55Button::A : X55Button::B;
    case SDL_CONTROLLER_BUTTON_X: return xboxLayout ? X55Button::Y : X55Button::X;
    case SDL_CONTROLLER_BUTTON_Y: return xboxLayout ? X55Button::X : X55Button::Y;
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: return X55Button::L1;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: return X55Button::R1;
    case SDL_CONTROLLER_BUTTON_BACK: return X55Button::Select;
    case SDL_CONTROLLER_BUTTON_START: return X55Button::Start;
    default: return X55Button::Select; // ignored by caller if unmapped
  }
}

bool IsMappedControllerButton(SDL_GameControllerButton b) {
  switch (b) {
    case SDL_CONTROLLER_BUTTON_DPAD_UP:
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
    case SDL_CONTROLLER_BUTTON_A:
    case SDL_CONTROLLER_BUTTON_B:
    case SDL_CONTROLLER_BUTTON_X:
    case SDL_CONTROLLER_BUTTON_Y:
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
    case SDL_CONTROLLER_BUTTON_BACK:
    case SDL_CONTROLLER_BUTTON_START:
      return true;
    default:
      return false;
  }
}

} // namespace
} // namespace neon85

int main(int /*argc*/, char* /*argv*/[]) {
  using namespace neon85;

  std::signal(SIGINT, OnTermSignal);
  std::signal(SIGTERM, OnTermSignal);

  const std::string baseDir = SetupPortableEnvironment();
  const std::string settingsPath = baseDir + "/conf/neon85_settings.cfg";
  const std::string fontsDir = baseDir + "/fonts";
  const std::string audioDir = baseDir + "/audio";

  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK | SDL_INIT_TIMER) != 0) {
    std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
    return 1;
  }

  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

  SDL_Window* window = SDL_CreateWindow(
      "NEON85 — X55 Desk Clock",
      SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
      kScreenW, kScreenH,
      SDL_WINDOW_OPENGL | SDL_WINDOW_SHOWN);
  if (!window) {
    std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
    SDL_Quit();
    return 1;
  }

  SDL_GLContext glCtx = SDL_GL_CreateContext(window);
  if (!glCtx) {
    std::fprintf(stderr, "SDL_GL_CreateContext failed: %s\n", SDL_GetError());
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 1;
  }
  SDL_GL_SetSwapInterval(1);

  ShaderBackdrop backdrop;
  if (!backdrop.Init(kScreenW, kScreenH, fontsDir)) {
    std::fprintf(stderr, "ShaderBackdrop::Init failed\n");
    return 1;
  }

  UiRenderer ui;
  if (!ui.Init(kScreenW, kScreenH, fontsDir)) {
    std::fprintf(stderr, "UiRenderer::Init failed (check fonts/)\n");
    return 1;
  }

  ClockFacesRenderer clockRenderer;
  RuntimeController app;

  std::time_t initEpoch = std::time(nullptr);
  std::tm initTm {};
  localtime_r(&initEpoch, &initTm);
  InitAppStateDefaults(app.st, initTm);
  LoadSettings(settingsPath, app.st.settings, app.st.alarms, app.st.worldCities, app.st.weatherLoc,
               app.st.timerTotalSec, app.st.timerSound);
  app.st.timerRemainSec = app.st.timerTotalSec;

  app.prevBackdrop = app.st.settings.backdropStyle;
  app.smoothPal.SetTarget(app.st.settings.palette, 0.01f);
  app.st.battery = ReadRocknixBattery();

  app.audio.Init(audioDir);
  app.audio.SyncAmbientMusic(app.st.settings.buttonSound, app.st.settings.backdropStyle);
  app.st.weatherClient.RequestFetch(app.st.weatherLoc);

  // Open all already-connected game controllers
  SDL_GameController* activePad = nullptr;
  for (int i = 0; i < SDL_NumJoysticks(); ++i) {
    if (SDL_IsGameController(i)) {
      activePad = SDL_GameControllerOpen(i);
      if (activePad) break;
    }
  }

  bool l2Down = false;
  bool r2Down = false;
  int heldStickDir = -1; // -1=none, 0=U, 1=D, 2=L, 3=R
  uint64_t nextStickRepeatMs = 0;
  int heldDpadBtn = -1;
  uint64_t nextDpadRepeatMs = 0;

  uint64_t prevTicks = SDL_GetTicks64();
  float timeSec = 0.0f;
  float batteryPollElapsed = 0.0f;

  while (!app.st.shouldQuit && !gSignalQuit.load()) {
    uint64_t nowMs = SDL_GetTicks64();
    float dt = std::clamp(static_cast<float>(nowMs - prevTicks) / 1000.0f, 0.001f, 0.1f);
    prevTicks = nowMs;
    timeSec += dt;

    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
      if (ev.type == SDL_QUIT) {
        app.st.shouldQuit = true;
      } else if (ev.type == SDL_CONTROLLERDEVICEADDED) {
        if (!activePad && SDL_IsGameController(ev.cdevice.which)) {
          activePad = SDL_GameControllerOpen(ev.cdevice.which);
        }
      } else if (ev.type == SDL_CONTROLLERDEVICEREMOVED) {
        if (activePad && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(activePad)) == ev.cdevice.which) {
          SDL_GameControllerClose(activePad);
          activePad = nullptr;
        }
      } else if (ev.type == SDL_CONTROLLERBUTTONDOWN) {
        auto rawBtn = static_cast<SDL_GameControllerButton>(ev.cbutton.button);
        if (IsMappedControllerButton(rawBtn)) {
          X55Button mapped = MapControllerButton(rawBtn, app.st.settings.xboxLayout);
          app.HandleX55Action(mapped, nowMs);
          if (rawBtn >= SDL_CONTROLLER_BUTTON_DPAD_UP && rawBtn <= SDL_CONTROLLER_BUTTON_DPAD_RIGHT) {
            heldDpadBtn = static_cast<int>(rawBtn);
            nextDpadRepeatMs = nowMs + 280;
          }
        }
      } else if (ev.type == SDL_CONTROLLERBUTTONUP) {
        if (static_cast<int>(ev.cbutton.button) == heldDpadBtn) {
          heldDpadBtn = -1;
        }
      } else if (ev.type == SDL_CONTROLLERAXISMOTION) {
        if (ev.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT) {
          bool pressed = (ev.caxis.value > 12000);
          if (pressed && !l2Down) app.HandleX55Action(X55Button::L2, nowMs);
          l2Down = pressed;
        } else if (ev.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) {
          bool pressed = (ev.caxis.value > 12000);
          if (pressed && !r2Down) app.HandleX55Action(X55Button::R2, nowMs);
          r2Down = pressed;
        }
      } else if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
        switch (ev.key.keysym.sym) {
          case SDLK_UP: case SDLK_w: app.HandleX55Action(X55Button::Up, nowMs); break;
          case SDLK_DOWN: case SDLK_s: app.HandleX55Action(X55Button::Down, nowMs); break;
          case SDLK_LEFT: case SDLK_a: app.HandleX55Action(X55Button::Left, nowMs); break;
          case SDLK_RIGHT: case SDLK_d: app.HandleX55Action(X55Button::Right, nowMs); break;
          case SDLK_RETURN: case SDLK_SPACE: app.HandleX55Action(X55Button::A, nowMs); break;
          case SDLK_ESCAPE: case SDLK_BACKSPACE: app.HandleX55Action(X55Button::B, nowMs); break;
          case SDLK_x: app.HandleX55Action(X55Button::X, nowMs); break;
          case SDLK_y: app.HandleX55Action(X55Button::Y, nowMs); break;
          case SDLK_q: case SDLK_PAGEUP: app.HandleX55Action(X55Button::L1, nowMs); break;
          case SDLK_e: case SDLK_PAGEDOWN: app.HandleX55Action(X55Button::R1, nowMs); break;
          case SDLK_1: case SDLK_LEFTBRACKET: app.HandleX55Action(X55Button::L2, nowMs); break;
          case SDLK_2: case SDLK_RIGHTBRACKET: app.HandleX55Action(X55Button::R2, nowMs); break;
          case SDLK_TAB: app.HandleX55Action(X55Button::Select, nowMs); break;
          case SDLK_m: case SDLK_F1: app.HandleX55Action(X55Button::Start, nowMs); break;
          default: break;
        }
      } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
        int winW = kScreenW, winH = kScreenH;
        SDL_GetWindowSize(window, &winW, &winH);
        float px = static_cast<float>(ev.button.x) * (static_cast<float>(kScreenW) / std::max(1, winW));
        float py = static_cast<float>(ev.button.y) * (static_cast<float>(kScreenH) / std::max(1, winH));
        app.HandlePointerTap(ui, px, py, nowMs);
      } else if (ev.type == SDL_FINGERDOWN) {
        app.HandlePointerTap(ui, ev.tfinger.x * static_cast<float>(kScreenW),
                             ev.tfinger.y * static_cast<float>(kScreenH), nowMs);
      } else if (ev.type == SDL_MOUSEWHEEL) {
        if (app.st.settingsOpen) {
          app.st.settingsScrollY = std::clamp(app.st.settingsScrollY - ev.wheel.y * 44, 0, MaxSettingsScroll());
        } else if (app.st.guideOpen) {
          int maxS = (app.st.guideTab == 0) ? 180 : 0;
          app.st.guideScrollY = std::clamp(app.st.guideScrollY - ev.wheel.y * 40, 0, maxS);
        }
      }
    }

    // D-pad key repeat
    if (heldDpadBtn >= 0 && nowMs >= nextDpadRepeatMs) {
      X55Button mapped = MapControllerButton(static_cast<SDL_GameControllerButton>(heldDpadBtn), app.st.settings.xboxLayout);
      app.HandleX55Action(mapped, nowMs);
      nextDpadRepeatMs = nowMs + 115;
    }

    // Left Analog Stick navigation with deadzone + repeat
    if (activePad) {
      int ax = SDL_GameControllerGetAxis(activePad, SDL_CONTROLLER_AXIS_LEFTX);
      int ay = SDL_GameControllerGetAxis(activePad, SDL_CONTROLLER_AXIS_LEFTY);
      int dir = -1;
      if (std::abs(ax) > 16000 || std::abs(ay) > 16000) {
        if (std::abs(ay) >= std::abs(ax)) dir = (ay < 0) ? 0 : 1;
        else dir = (ax < 0) ? 2 : 3;
      }
      if (dir >= 0) {
        if (dir != heldStickDir) {
          heldStickDir = dir;
          static const X55Button kDirBtns[4] = {X55Button::Up, X55Button::Down, X55Button::Left, X55Button::Right};
          app.HandleX55Action(kDirBtns[dir], nowMs);
          nextStickRepeatMs = nowMs + 280;
        } else if (nowMs >= nextStickRepeatMs) {
          static const X55Button kDirBtns[4] = {X55Button::Up, X55Button::Down, X55Button::Left, X55Button::Right};
          app.HandleX55Action(kDirBtns[dir], nowMs);
          nextStickRepeatMs = nowMs + 115;
        }
      } else {
        heldStickDir = -1;
      }
    }

    // Update timers & smooth transitions
    app.smoothPal.Update(dt);
    if (app.backdropMix < 1.0f) {
      app.backdropMix = std::min(1.0f, app.backdropMix + dt / 0.85f);
    }

    if (app.st.hudToastTimer > 0.0f) {
      app.st.hudToastTimer = std::max(0.0f, app.st.hudToastTimer - dt);
    }

    if (app.st.settings.hudMode == HudVisibilityMode::Auto && app.st.autoControlsVisible) {
      app.st.autoControlsTimer -= dt;
      if (app.st.autoControlsTimer <= 0.0f) {
        app.st.autoControlsVisible = false;
      }
    }

    if (app.st.settings.autoBackdrop) {
      app.autoBackdropElapsed += dt;
      if (app.autoBackdropElapsed >= 30.0f) {
        app.autoBackdropElapsed = 0.0f;
        int next = (static_cast<int>(app.st.settings.backdropStyle) + 1) % static_cast<int>(BackdropStyle::Count);
        app.SetBackdrop(static_cast<BackdropStyle>(next), false);
      }
    }

    if (app.st.settings.autoPalette) {
      app.autoPaletteElapsed += dt;
      if (app.autoPaletteElapsed >= 10.0f) {
        app.autoPaletteElapsed = 0.0f;
        int next = (static_cast<int>(app.st.settings.palette) + 1) % static_cast<int>(NeonPalette::Count);
        app.SetPalette(static_cast<NeonPalette>(next), false, 1.0f);
      }
    }

    // Persistent background countdown timer
    if (app.st.timerRunning && !app.st.timerFinished) {
      double secNow = static_cast<double>(nowMs) / 1000.0;
      if (secNow - app.st.timerLastTickSec >= 1.0) {
        int ticks = static_cast<int>(secNow - app.st.timerLastTickSec);
        app.st.timerLastTickSec += static_cast<double>(ticks);
        app.st.timerRemainSec = std::max(0, app.st.timerRemainSec - ticks);
        if (app.st.timerRemainSec == 0) {
          app.st.timerRunning = false;
          app.st.timerFinished = true;
          app.audio.StartLoopingAlarm(app.st.timerSound);
        }
      }
    }

    // Current wall clock + background alarm matcher
    std::time_t unixNow = std::time(nullptr);
    std::tm tmNow {};
    localtime_r(&unixNow, &tmNow);

    int minuteKey = tmNow.tm_yday * 1440 + tmNow.tm_hour * 60 + tmNow.tm_min;
    if (minuteKey != app.st.lastAlarmCheckMinuteKey) {
      app.st.lastAlarmCheckMinuteKey = minuteKey;
      for (const auto& a : app.st.alarms) {
        if (a.enabled && a.hour == tmNow.tm_hour && a.minute == tmNow.tm_min &&
            a.days[std::clamp(tmNow.tm_wday, 0, 6)]) {
          app.st.ringingAlarmId = a.id;
          char tbuf[16];
          std::snprintf(tbuf, sizeof(tbuf), "%02d:%02d", a.hour, a.minute);
          app.st.ringingAlarmTime = tbuf;
          app.st.ringingAlarmLabel = a.label;
          app.audio.StartLoopingAlarm(a.sound);
          break;
        }
      }
    }

    // Periodic ROCKNIX battery check (every 15s)
    batteryPollElapsed += dt;
    if (batteryPollElapsed >= 15.0f) {
      batteryPollElapsed = 0.0f;
      app.st.battery = ReadRocknixBattery();
    }

    // Immediate atomic settings save whenever any setting or alarm changes
    if (app.dirtySettings) {
      SaveSettings(settingsPath, app.st.settings, app.st.alarms, app.st.worldCities, app.st.weatherLoc,
                   app.st.timerTotalSec, app.st.timerSound);
      app.dirtySettings = false;
    }

    // Render frame
    app.st.uiTimeSec = timeSec;
    PaletteTheme theme = app.smoothPal.Current();
    backdrop.Render(app.st.settings.backdropStyle, app.prevBackdrop, app.backdropMix,
                    theme, timeSec, app.st.settings.ecoMode, app.st.settings.scanlines);

    int drawW = kScreenW, drawH = kScreenH;
    SDL_GL_GetDrawableSize(window, &drawW, &drawH);
    glViewport(0, 0, drawW, drawH);

    ui.BeginFrame(backdrop.BlurredTexture(), backdrop.SubtleBlurredTexture());

    if (app.st.weatherOpen) {
      RenderWeatherView(ui, app.st, theme);
    } else {
      switch (app.st.mode) {
        case AppMode::Clock:
          clockRenderer.Render(ui, tmNow, timeSec, dt, app.st.settings.clockStyle,
                               app.st.settings.is24Hour, app.st.settings.showSeconds,
                               app.st.settings.ecoMode, theme);
          break;
        case AppMode::Calendar:
          RenderCalendarView(ui, app.st, tmNow, theme);
          break;
        case AppMode::Stopwatch:
          RenderStopwatchView(ui, app.st, nowMs, theme);
          break;
        case AppMode::Timer:
          RenderTimerView(ui, app.st, theme);
          break;
        case AppMode::Alarms:
          RenderAlarmsView(ui, app.st, tmNow, theme);
          break;
        case AppMode::World:
          RenderWorldClockView(ui, app.st, unixNow, theme);
          break;
        default:
          break;
      }
    }

    RenderHeaderAndDock(ui, app.st, theme);
    RenderSettingsDrawer(ui, app.st, theme);
    RenderGuideModal(ui, app.st, theme);
    RenderOverlays(ui, app.st, theme);

    if (app.st.settings.scanlines) {
      ui.DrawCrtOverlay(timeSec);
    }

    SDL_GL_SwapWindow(window);

    // Eco mode saves ~40% power on RK3566 by pacing loop near ~30 FPS
    if (app.st.settings.ecoMode) {
      SDL_Delay(22);
    }
  }

  SaveSettings(settingsPath, app.st.settings, app.st.alarms, app.st.worldCities, app.st.weatherLoc,
               app.st.timerTotalSec, app.st.timerSound);
  app.audio.Shutdown();
  if (activePad) SDL_GameControllerClose(activePad);
  ui.Shutdown();
  backdrop.Shutdown();
  SDL_GL_DeleteContext(glCtx);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return 0;
}
