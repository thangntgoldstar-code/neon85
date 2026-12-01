#include "views.hpp"
#include "theme.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace neon85 {

namespace {

constexpr float kPi = 3.14159265358979323846f;

ColorRGBA Rgba(const ColorRGB& c, float a = 1.0f) { return {c.r, c.g, c.b, a}; }
ColorRGBA Rgba(const ColorRGBA& c, float a) { return {c.r, c.g, c.b, c.a * a}; }

const char* kPresetAlarmLabels[6] = {
    "Thức dậy", "Chào buổi sáng", "Nghỉ ngơi", "Giờ chơi retro", "Uống nước", "Họp / Việc"
};
const char* kDayLabels[7] = {"CN", "T2", "T3", "T4", "T5", "T6", "T7"};
const char* kModeLabels[6] = {"Đồng hồ", "Lịch", "Bấm giờ", "Đếm lùi", "Báo thức", "Quốc tế"};
const UiIcon kModeIcons[6] = {
    UiIcon::Clock, UiIcon::Calendar, UiIcon::Timer, UiIcon::Hourglass, UiIcon::AlarmClock, UiIcon::Globe
};

ColorRGBA WeatherIconColor(UiIcon ic) {
  switch (ic) {
    case UiIcon::Sun: return {0.99f, 0.83f, 0.30f, 1.0f};
    case UiIcon::CloudSun: return {0.99f, 0.89f, 0.54f, 1.0f};
    case UiIcon::CloudRain: return {0.40f, 0.91f, 0.98f, 1.0f};
    case UiIcon::CloudLightning: return {0.94f, 0.67f, 0.99f, 1.0f};
    case UiIcon::CloudSnow: return {0.73f, 0.90f, 0.99f, 1.0f};
    case UiIcon::CloudFog:
    case UiIcon::Cloud:
    default: return {0.78f, 0.82f, 1.00f, 1.0f};
  }
}

void FormatStopwatchParts(uint64_t ms, std::string& outMain, std::string& outCentis, bool& outHasHours) {
  uint64_t totalCs = ms / 10;
  uint64_t cs = totalCs % 100;
  uint64_t totalSec = totalCs / 100;
  uint64_t sec = totalSec % 60;
  uint64_t min = (totalSec / 60) % 60;
  uint64_t hr = totalSec / 3600;
  outHasHours = (hr > 0);
  char mbuf[24], cbuf[8];
  if (hr > 0) {
    std::snprintf(mbuf, sizeof(mbuf), "%02llu:%02llu:%02llu",
                  (unsigned long long)hr, (unsigned long long)min, (unsigned long long)sec);
  } else {
    std::snprintf(mbuf, sizeof(mbuf), "%02llu:%02llu",
                  (unsigned long long)min, (unsigned long long)sec);
  }
  std::snprintf(cbuf, sizeof(cbuf), ".%02llu", (unsigned long long)cs);
  outMain = mbuf;
  outCentis = cbuf;
}

int DaysInMonth(int y, int m) {
  static const int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || (y % 400 == 0))) return 29;
  return kDays[std::clamp(m - 1, 0, 11)];
}

int WeekdayMondayFirst(int d, int m, int y) {
  static const int t[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  int yy = y - (m < 3 ? 1 : 0);
  int sun0 = (yy + yy / 4 - yy / 100 + yy / 400 + t[m - 1] + d) % 7;
  return (sun0 + 6) % 7;
}

void DrawLiveClockInline(UiRenderer& ui, const std::tm& tmNow, bool is24Hour, bool showSeconds,
                         float x, float y, int sizePx, const PaletteTheme& theme, bool center = false) {
  int hDisp = is24Hour ? tmNow.tm_hour : (tmNow.tm_hour % 12 == 0 ? 12 : tmNow.tm_hour % 12);
  char mainBuf[16];
  std::snprintf(mainBuf, sizeof(mainBuf), "%02d:%02d", hDisp, tmNow.tm_min);
  char secBuf[8];
  std::snprintf(secBuf, sizeof(secBuf), ":%02d", tmNow.tm_sec);
  const char* period = is24Hour ? "" : (tmNow.tm_hour >= 12 ? "PM" : "AM");

  float mainW = ui.MeasureText(mainBuf, sizePx, FontFamily::Display);
  int secSize = std::max(13, static_cast<int>(sizePx * 0.50f));
  float secW = showSeconds ? ui.MeasureText(secBuf, secSize, FontFamily::Display) + 3.f : 0.f;
  int perSize = std::max(11, static_cast<int>(sizePx * 0.36f));
  float perW = is24Hour ? 0.f : (ui.MeasureText(period, perSize, FontFamily::Display) + 6.f);
  float totalW = mainW + secW + perW;
  float startX = center ? (x - totalW * 0.5f) : x;

  ColorRGBA glow = Rgba(theme.primary, 0.78f);
  ColorRGBA white{1.f, 1.f, 1.f, 1.f};
  ui.DrawTextEx(mainBuf, startX, y, sizePx, white, white, true, TextAlign::Left, FontFamily::Display, &glow, 10.f);
  float curX = startX + mainW + 3.f;
  if (showSeconds) {
    ColorRGBA secCol = Rgba(theme.accent, 0.98f);
    ColorRGBA secGlow = Rgba(theme.accent, 0.6f);
    ui.DrawTextEx(secBuf, curX, y, secSize, secCol, secCol, true, TextAlign::Left, FontFamily::Display, &secGlow, 6.f);
    curX += secW;
  }
  if (!is24Hour) {
    ColorRGBA perCol = Rgba(theme.secondary, 0.95f);
    ui.DrawTextEx(period, curX + 4.f, y, perSize, perCol, perCol, true, TextAlign::Left, FontFamily::Display);
  }
}

void DrawPillSwitch(UiRenderer& ui, float x, float y, float w, float h, bool checked, const PaletteTheme& theme) {
  ColorRGBA fill = checked ? Rgba(theme.primary, 0.80f) : ColorRGBA{0.04f, 0.09f, 0.30f, 0.50f};
  ColorRGBA border = checked ? Rgba(theme.primary, 0.95f) : ColorRGBA{0.51f, 0.55f, 0.97f, 0.32f};
  ui.DrawRoundedRect(x, y, w, h, h * 0.5f, fill, border, 1.1f);
  float r = h * 0.37f;
  float knobX = checked ? (x + w - h * 0.5f) : (x + h * 0.5f);
  ui.DrawCircle(knobX, y + h * 0.5f, r, {1.f, 1.f, 1.f, 0.98f}, {0.f, 0.f, 0.f, 0.15f}, 0.8f);
}

// =========================================================================
// World Continent Polygons (exact match to WorldClockView.tsx)
// =========================================================================
struct LngLat { float lng, lat; };

const std::vector<std::vector<LngLat>>& ContinentPolygons() {
  static const std::vector<std::vector<LngLat>> kPolys = {
      // North America
      {{-168, 65}, {-162, 70}, {-138, 69}, {-122, 72}, {-95, 70}, {-82, 64}, {-66, 60}, {-54, 48}, {-67, 44}, {-76, 35}, {-81, 25}, {-88, 21}, {-97, 26}, {-96, 19}, {-84, 10}, {-78, 8}, {-84, 12}, {-92, 15}, {-105, 20}, {-112, 28}, {-117, 32}, {-124, 41}, {-125, 49}, {-135, 57}, {-152, 60}, {-166, 61}},
      // Greenland
      {{-52, 60}, {-42, 60}, {-20, 70}, {-18, 80}, {-45, 83}, {-68, 77}, {-56, 68}},
      // South America
      {{-78, 9}, {-72, 12}, {-61, 10}, {-50, 2}, {-35, -6}, {-39, -15}, {-41, -22}, {-52, -33}, {-63, -41}, {-68, -54}, {-74, -53}, {-73, -40}, {-71, -28}, {-70, -18}, {-78, -12}, {-81, -5}},
      // Europe
      {{-9, 37}, {-9, 43}, {-2, 43}, {2, 49}, {8, 54}, {6, 60}, {12, 68}, {28, 71}, {42, 67}, {56, 66}, {52, 52}, {40, 46}, {30, 45}, {24, 38}, {18, 40}, {14, 45}, {8, 44}, {3, 42}, {-5, 36}},
      // UK & Ireland
      {{-10, 51}, {-6, 58}, {1, 57}, {2, 51}, {-5, 50}},
      // Africa
      {{-17, 15}, {-13, 28}, {-6, 35}, {10, 37}, {12, 33}, {25, 31}, {33, 31}, {43, 12}, {51, 12}, {49, 3}, {40, -6}, {40, -16}, {34, -26}, {26, -34}, {18, -34}, {14, -22}, {12, -12}, {9, 4}, {2, 6}, {-8, 5}, {-14, 10}},
      // Madagascar
      {{44, -25}, {47, -25}, {50, -14}, {47, -13}},
      // Asia
      {{28, 41}, {42, 43}, {52, 40}, {56, 52}, {60, 68}, {85, 73}, {110, 75}, {140, 72}, {172, 66}, {164, 58}, {145, 54}, {140, 44}, {129, 35}, {122, 38}, {121, 30}, {114, 22}, {108, 16}, {109, 10}, {103, 2}, {99, 12}, {96, 17}, {90, 22}, {80, 8}, {72, 20}, {66, 25}, {57, 26}, {48, 30}, {38, 20}, {43, 13}, {34, 29}},
      // Japan
      {{130, 31}, {136, 34}, {141, 38}, {145, 44}, {140, 43}, {136, 37}, {131, 34}},
      // SE Asia Maritime
      {{96, 5}, {106, -7}, {118, -8}, {127, -6}, {126, 16}, {120, 18}, {115, 6}, {104, -2}},
      // Australia
      {{114, -22}, {122, -17}, {131, -12}, {136, -12}, {142, -11}, {146, -18}, {153, -27}, {150, -37}, {140, -38}, {132, -32}, {122, -34}, {115, -34}, {114, -28}},
      // New Zealand
      {{167, -46}, {173, -43}, {178, -37}, {174, -35}, {172, -41}, {166, -45}},
  };
  return kPolys;
}

bool PointInPoly(float lng, float lat, const std::vector<LngLat>& poly) {
  bool inside = false;
  int n = static_cast<int>(poly.size());
  for (int i = 0, j = n - 1; i < n; j = i++) {
    float xi = poly[i].lng, yi = poly[i].lat;
    float xj = poly[j].lng, yj = poly[j].lat;
    bool intersect = ((yi > lat) != (yj > lat)) &&
                     (lng < ((xj - xi) * (lat - yi)) / (yj - yi + 1e-6f) + xi);
    if (intersect) inside = !inside;
  }
  return inside;
}

const std::vector<Vec2>& GetWorldContinentDots() {
  static std::vector<Vec2> sDots;
  if (sDots.empty()) {
    const auto& polys = ContinentPolygons();
    for (float lat = 80.0f; lat >= -56.0f; lat -= 2.8f) {
      for (float lng = -176.0f; lng <= 178.0f; lng += 2.9f) {
        bool hit = false;
        for (const auto& p : polys) {
          if (PointInPoly(lng, lat, p)) {
            hit = true;
            break;
          }
        }
        if (hit) {
          sDots.push_back(ProjectWorldMap(lng, lat));
        }
      }
    }
  }
  return sDots;
}

void FormatForecastDate(const std::string& dateStr, int idx, std::string& outDay, std::string& outDate) {
  static const char* kWk[7] = {"CN", "Thứ 2", "Thứ 3", "Thứ 4", "Thứ 5", "Thứ 6", "Thứ 7"};
  int y = 0, m = 0, d = 0;
  if (std::sscanf(dateStr.c_str(), "%d-%d-%d", &y, &m, &d) == 3) {
    char db[16];
    std::snprintf(db, sizeof(db), "%02d/%02d", d, m);
    outDate = db;
    if (idx == 0) {
      outDay = "Hôm nay";
    } else {
      int sun0 = (WeekdayMondayFirst(d, m, y) + 1) % 7;
      outDay = kWk[sun0];
    }
  } else {
    outDay = dateStr;
    outDate.clear();
  }
}

void FormatCityTime(std::time_t unixNow, int offsetMinutes, bool is24Hour,
                    std::string& outTime, std::string& outPeriod,
                    std::string& outDateLabel, std::string& outOffsetText, bool& outIsDay) {
  std::time_t localEpoch = unixNow + static_cast<std::time_t>(offsetMinutes) * 60;
  std::tm gmt {};
  gmtime_r(&localEpoch, &gmt);
  int h24 = gmt.tm_hour;
  int hDisp = is24Hour ? h24 : (h24 % 12 == 0 ? 12 : h24 % 12);
  char tbuf[16];
  std::snprintf(tbuf, sizeof(tbuf), "%02d:%02d", hDisp, gmt.tm_min);
  outTime = tbuf;
  outPeriod = is24Hour ? "" : (h24 >= 12 ? "PM" : "AM");
  outIsDay = (h24 >= 6 && h24 < 18);

  static const char* kWkShort[7] = {"CN", "Th 2", "Th 3", "Th 4", "Th 5", "Th 6", "Th 7"};
  char dbuf[32];
  std::snprintf(dbuf, sizeof(dbuf), "%s, %02d/%02d", kWkShort[std::clamp(gmt.tm_wday, 0, 6)],
                gmt.tm_mday, gmt.tm_mon + 1);
  outDateLabel = dbuf;

  // Local timezone offset vs device localtime
  std::tm sysLocal {};
  localtime_r(&unixNow, &sysLocal);
  std::tm sysUtc {};
  gmtime_r(&unixNow, &sysUtc);
  int sysOffMin = (sysLocal.tm_hour - sysUtc.tm_hour) * 60 + (sysLocal.tm_min - sysUtc.tm_min);
  if (sysLocal.tm_yday != sysUtc.tm_yday) {
    int dayDiff = sysLocal.tm_yday - sysUtc.tm_yday;
    if (dayDiff > 1) dayDiff = -1;
    else if (dayDiff < -1) dayDiff = 1;
    sysOffMin += dayDiff * 1440;
  }
  int diffHours = static_cast<int>(std::lround(static_cast<float>(offsetMinutes - sysOffMin) / 60.0f));
  if (diffHours == 0) outOffsetText = "Cùng giờ địa phương";
  else {
    char obuf[32];
    std::snprintf(obuf, sizeof(obuf), "%s%d giờ", diffHours > 0 ? "+" : "", diffHours);
    outOffsetText = obuf;
  }
}

bool CityMatchesRegionTab(const WorldCity& c, int regionTab) {
  if (regionTab == 0) return true;
  if (regionTab == 1) return c.id.rfind("Asia/", 0) == 0;
  if (regionTab == 2) return c.id.rfind("Europe/", 0) == 0 || c.id.rfind("Atlantic/", 0) == 0;
  if (regionTab == 3) return c.id.rfind("Africa/", 0) == 0;
  if (regionTab == 4) return c.id.rfind("America/", 0) == 0 || c.id == "Pacific/Honolulu";
  if (regionTab == 5) return c.id.rfind("Australia/", 0) == 0 || (c.id.rfind("Pacific/", 0) == 0 && c.id != "Pacific/Honolulu");
  return true;
}

} // namespace

// =========================================================================
// Shared Settings Grid Layout & 2D D-Pad Navigation
// =========================================================================
RectF GetSettingsItemBounds(int idx) {
  // Panel x = 812..1280 (w=468). Content x = 832, w = 428.
  constexpr float kX = 832.0f;
  constexpr float kW = 428.0f;
  float y = 92.0f;

  // Section 0: HUD Mode (3 cols, idx 0..2)
  y += 24.0f; // section header
  {
    float colW = (kW - 16.0f) / 3.0f;
    if (idx >= 0 && idx <= 2) {
      return {kX + idx * (colW + 8.0f), y, colW, 52.0f};
    }
    y += 52.0f + 16.0f;
  }

  // Section 1: Clock Styles (2 cols, idx 3..12 = 10 items = 5 rows)
  y += 24.0f;
  {
    float colW = (kW - 8.0f) / 2.0f;
    if (idx >= 3 && idx <= 12) {
      int k = idx - 3;
      int row = k / 2, col = k % 2;
      return {kX + col * (colW + 8.0f), y + row * 44.0f, colW, 38.0f};
    }
    y += 5 * 44.0f + 12.0f;
  }

  // Section 2: Backdrops (2 cols, idx 13..26 = 14 items = 7 rows) + AutoBG (idx 27)
  y += 24.0f;
  {
    float colW = (kW - 8.0f) / 2.0f;
    if (idx >= 13 && idx <= 26) {
      int k = idx - 13;
      int row = k / 2, col = k % 2;
      return {kX + col * (colW + 8.0f), y + row * 52.0f, colW, 46.0f};
    }
    y += 7 * 52.0f;
    if (idx == 27) {
      return {kX, y, kW, 40.0f};
    }
    y += 40.0f + 16.0f;
  }

  // Section 3: Palettes (2 cols, idx 28..45 = 18 items = 9 rows) + AutoPal (idx 46)
  y += 24.0f;
  {
    float colW = (kW - 8.0f) / 2.0f;
    if (idx >= 28 && idx <= 45) {
      int k = idx - 28;
      int row = k / 2, col = k % 2;
      return {kX + col * (colW + 8.0f), y + row * 44.0f, colW, 38.0f};
    }
    y += 9 * 44.0f;
    if (idx == 46) {
      return {kX, y, kW, 40.0f};
    }
    y += 40.0f + 16.0f;
  }

  // Section 4: 6 Toggles (idx 47..52)
  if (idx >= 47 && idx <= 52) {
    int k = idx - 47;
    return {kX, y + k * 62.0f, kW, 54.0f};
  }
  y += 6 * 62.0f + 14.0f;

  // Section 5: Footer Guide (idx 53) & About (idx 54)
  if (idx == 53) return {kX, y, kW, 52.0f};
  return {kX, y + 60.0f, kW, 52.0f};
}

int StepSettingsFocus(int cur, X55Button dir) {
  auto colsFor = [](int i) -> int {
    if (i >= 0 && i <= 2) return 3;
    if ((i >= 3 && i <= 12) || (i >= 13 && i <= 26) || (i >= 28 && i <= 45)) return 2;
    return 1;
  };
  auto sectionStart = [](int i) -> int {
    if (i <= 2) return 0;
    if (i <= 12) return 3;
    if (i <= 26) return 13;
    if (i == 27) return 27;
    if (i <= 45) return 28;
    if (i == 46) return 46;
    if (i <= 52) return 47;
    return i;
  };
  auto sectionEnd = [](int i) -> int {
    if (i <= 2) return 2;
    if (i <= 12) return 12;
    if (i <= 26) return 26;
    if (i == 27) return 27;
    if (i <= 45) return 45;
    if (i == 46) return 46;
    if (i <= 52) return 52;
    return 54;
  };

  if (dir == X55Button::Left) {
    return (cur - 1 + kSettingsItemCount) % kSettingsItemCount;
  }
  if (dir == X55Button::Right) {
    return (cur + 1) % kSettingsItemCount;
  }

  int c = colsFor(cur);
  int s0 = sectionStart(cur);
  int s1 = sectionEnd(cur);
  if (dir == X55Button::Up) {
    if (c > 1) {
      int up = cur - c;
      if (up >= s0) return up;
      return std::max(0, s0 - 1);
    }
    return (cur - 1 + kSettingsItemCount) % kSettingsItemCount;
  }
  if (dir == X55Button::Down) {
    if (c > 1) {
      int dn = cur + c;
      if (dn <= s1) return dn;
      return std::min(kSettingsItemCount - 1, s1 + 1);
    }
    return (cur + 1) % kSettingsItemCount;
  }
  return cur;
}

Vec2 ProjectWorldMap(float lng, float lat) {
  // SVG viewBox (22, 14, 965, 415) mapped cleanly onto borderless 1280x720 map area:
  // x in [72..1208], y in [78..532]
  float sx = ((lng + 180.0f) / 360.0f) * 1000.0f;
  float sy = ((84.0f - lat) / 142.0f) * 430.0f + 10.0f;
  float nx = (sx - 22.0f) / 965.0f;
  float ny = (sy - 14.0f) / 415.0f;
  return {72.0f + nx * 1136.0f, 78.0f + ny * 454.0f};
}

std::vector<int> GetFilteredWorldCatalogIndices(const AppRuntimeState& st) {
  std::vector<int> indices;
  for (int i = 0; i < static_cast<int>(st.worldCatalog.size()); ++i) {
    const auto& item = st.worldCatalog[i];
    bool alreadyAdded = false;
    for (const auto& c : st.worldCities) {
      if (c.id == item.id) {
        alreadyAdded = true;
        break;
      }
    }
    if (!alreadyAdded && CityMatchesRegionTab(item, st.worldRegionTab)) {
      indices.push_back(i);
    }
  }
  return indices;
}

// =========================================================================
// App Defaults
// =========================================================================
void InitAppStateDefaults(AppRuntimeState& st, const std::tm& tmNow) {
  st.calViewYear = tmNow.tm_year + 1900;
  st.calViewMonth = tmNow.tm_mon + 1;
  st.calSelDay = tmNow.tm_mday;
  st.calSelMonth = st.calViewMonth;
  st.calSelYear = st.calViewYear;

  st.alarms = {
      {"alarm-1", 7, 0, "Chào buổi sáng", true, {false, true, true, true, true, true, false}, AlarmSoundId::Outrun},
      {"alarm-2", 21, 30, "Giờ chơi retro", false, {true, false, false, false, false, false, true}, AlarmSoundId::Crystal},
  };
  st.worldCities = DefaultWorldCities();
  st.worldCatalog = CatalogWorldCities();
}

// =========================================================================
// Header, Top Chips, Clock Styles Strip, Battery & Bottom Floating Mode Dock
// =========================================================================
void RenderHeaderAndDock(UiRenderer& ui, const AppRuntimeState& st, const PaletteTheme& theme) {
  bool hideAll = (st.settings.hudMode == HudVisibilityMode::Hidden);
  bool showSec = !hideAll && (st.settings.hudMode == HudVisibilityMode::Always || st.autoControlsVisible);

  if (hideAll) return;

  // 1. Top-left unboxed Weather Trigger (with colored WMO icon + subtitle)
  if (!st.weatherOpen) {
    WeatherData wd = st.weatherClient.CurrentData();
    UiIcon wIcon = wd.valid ? ui.MapWmoToIcon(wd.weatherCode, wd.isDay) : UiIcon::CloudSun;
    ColorRGBA iconCol = wd.valid ? WeatherIconColor(wIcon) : ColorRGBA{0.72f, 0.78f, 1.0f, 0.88f};
    ColorRGBA iconGlow = Rgba(iconCol, 0.45f);
    ui.DrawIcon(wIcon, 34.f, 33.f, 25.f, iconCol, &iconGlow);

    char topLine[96];
    if (wd.valid) {
      std::snprintf(topLine, sizeof(topLine), "%d°C  %s", wd.temperature, st.weatherLoc.name.c_str());
    } else {
      std::snprintf(topLine, sizeof(topLine), "--°C  %s", st.weatherLoc.name.c_str());
    }
    ui.DrawTextEx(topLine, 54.f, 30.f, 16, {1.f, 1.f, 1.f, 0.96f}, {1.f, 1.f, 1.f, 0.96f}, false,
                  TextAlign::Left, FontFamily::Bold);

    std::string subLine = wd.valid ? MapWmoCodeLabel(wd.weatherCode)
                                   : (st.weatherClient.IsLoading() ? "Đang cập nhật..." : "Nhấn ↑ xem thời tiết");
    ui.DrawTextEx(subLine, 54.f, 46.f, 11, {0.84f, 0.88f, 1.0f, 0.80f}, {0.84f, 0.88f, 1.0f, 0.80f},
                  false, TextAlign::Left, FontFamily::Regular);
  }

  // 2. Top-right secondary controls matching App.tsx
  if (showSec) {
    float rx = 1260.f;

    // Settings square icon trigger [SlidersHorizontal]
    rx -= 38.f;
    ui.DrawRoundedRect(rx, 14.f, 38.f, 38.f, 11.f,
                       {0.04f, 0.08f, 0.27f, 0.36f}, {0.65f, 0.72f, 1.0f, 0.24f}, 1.1f, true, true);
    ui.DrawIcon(UiIcon::SlidersHorizontal, rx + 19.f, 33.f, 17.f, {0.92f, 0.95f, 1.0f, 0.95f});
    rx -= 7.f;

    auto drawChip = [&](UiIcon ic, bool hasIcon, const ColorRGBA& icCol, const std::string& label, bool ecoActive = false, bool muted = false) {
      float tw = ui.MeasureText(label, 12, FontFamily::Bold);
      float cw = tw + (hasIcon ? 40.f : 24.f);
      rx -= cw;
      ColorRGBA fill = ecoActive ? ColorRGBA{0.06f, 0.44f, 0.36f, 0.36f} : ColorRGBA{0.04f, 0.08f, 0.27f, 0.36f};
      ColorRGBA border = ecoActive ? ColorRGBA{0.25f, 0.90f, 0.65f, 0.62f} : ColorRGBA{0.65f, 0.72f, 1.0f, 0.24f};
      ColorRGBA txtCol = ecoActive ? ColorRGBA{0.72f, 0.98f, 0.84f, 0.98f}
                                   : (muted ? ColorRGBA{0.70f, 0.76f, 0.96f, 0.68f} : ColorRGBA{0.94f, 0.96f, 1.0f, 0.95f});
      ui.DrawRoundedRect(rx, 14.f, cw, 38.f, 11.f, fill, border, 1.1f, true, true);
      if (hasIcon) {
        ui.DrawIcon(ic, rx + 18.f, 33.f, 15.f, icCol);
        ui.DrawTextEx(label, rx + 30.f, 37.f, 12, txtCol, txtCol, false, TextAlign::Left, FontFamily::Bold);
      } else {
        ui.DrawTextEx(label, rx + cw * 0.5f, 37.f, 12, txtCol, txtCol, false, TextAlign::Center, FontFamily::Bold);
      }
      rx -= 7.f;
    };

    // Sound toggle
    drawChip(st.settings.buttonSound ? UiIcon::Volume2 : UiIcon::VolumeX, true,
             st.settings.buttonSound ? Rgba(theme.accent, 0.98f) : ColorRGBA{0.70f, 0.76f, 0.96f, 0.70f},
             st.settings.buttonSound ? "Nhạc" : "Tắt âm", false, !st.settings.buttonSound);

    // Eco toggle
    drawChip(UiIcon::Leaf, true,
             st.settings.ecoMode ? ColorRGBA{0.42f, 0.94f, 0.72f, 1.f} : ColorRGBA{0.88f, 0.92f, 1.f, 0.88f},
             "Eco", st.settings.ecoMode);

    // 12H / 24H
    drawChip(UiIcon::Clock, false, {1, 1, 1, 1}, st.settings.is24Hour ? "24H" : "12H");

    // Palette chip
    std::string palLbl = st.settings.autoPalette ? (std::string("Tự động · ") + theme.name) : std::string(theme.name);
    drawChip(UiIcon::Palette, true, Rgba(theme.primary, 0.98f), palLbl);

    // Backdrop chip
    std::string bgMeta = GetBackdropMeta(st.settings.backdropStyle).label;
    std::string bgLbl = st.settings.autoBackdrop ? ("Tự động · " + bgMeta) : bgMeta;
    drawChip(UiIcon::Layers, true, Rgba(theme.accent, 0.98f), bgLbl);
  }

  // 3. Bottom-left unboxed Battery + %
  ColorRGBA batCol = st.battery.charging
                         ? ColorRGBA{0.42f, 0.92f, 0.72f, 0.95f}
                         : (st.battery.level <= 20 ? ColorRGBA{0.98f, 0.44f, 0.52f, 0.95f}
                                                   : ColorRGBA{0.40f, 0.86f, 0.98f, 0.95f});
  ui.DrawRoundedRect(18.f, 682.f, 25.f, 14.f, 3.5f, {0, 0, 0, 0}, batCol, 1.6f);
  ui.DrawRoundedRect(43.5f, 686.f, 3.f, 6.f, 1.f, batCol, {0, 0, 0, 0}, 0.f);
  float fillW = std::max(2.f, 19.f * (static_cast<float>(st.battery.level) / 100.0f));
  ui.DrawRoundedRect(21.f, 685.f, fillW, 8.f, 1.5f, batCol, {0, 0, 0, 0}, 0.f);
  if (st.battery.charging) {
    ui.DrawIcon(UiIcon::BatteryCharging, 30.5f, 689.f, 12.f, {1, 1, 1, 0.98f});
  }
  char bbuf[16];
  std::snprintf(bbuf, sizeof(bbuf), "%d%%", st.battery.level);
  ui.DrawTextEx(bbuf, 52.f, 694.f, 13, batCol, batCol, false, TextAlign::Left, FontFamily::Display);

  // 4. Clock styles pill bar above dock (Clock mode + showSec)
  if (!st.weatherOpen && st.mode == AppMode::Clock && showSec) {
    float totalW = 0.f;
    float widths[10];
    for (int i = 0; i < static_cast<int>(ClockStyle::Count); ++i) {
      widths[i] = ui.MeasureText(GetClockStyleMeta(static_cast<ClockStyle>(i)).shortLabel, 12, FontFamily::Bold) + 20.f;
      totalW += widths[i] + 6.f;
    }
    totalW -= 6.f;
    float sx = 640.f - totalW * 0.5f;
    for (int i = 0; i < static_cast<int>(ClockStyle::Count); ++i) {
      bool act = (static_cast<int>(st.settings.clockStyle) == i);
      if (act) {
        if (!st.settings.ecoMode) {
          ui.DrawRoundedRectGlow(sx, 619.f, widths[i], 25.f, 8.f, Rgba(theme.primary, 0.28f), 7.5f, true);
        }
        ui.DrawRoundedRectGradient(sx, 619.f, widths[i], 25.f, 8.f,
                                   Rgba(theme.primary, 0.24f), Rgba(theme.secondary, 0.20f), false,
                                   Rgba(theme.primary, 0.78f), 1.4f, true, false);
      }
      ColorRGBA tc = act ? ColorRGBA{1.f, 1.f, 1.f, 1.f} : ColorRGBA{0.78f, 0.83f, 1.0f, 0.74f};
      ui.DrawTextEx(GetClockStyleMeta(static_cast<ClockStyle>(i)).shortLabel,
                    sx + widths[i] * 0.5f, 636.f, 12, tc, tc, false, TextAlign::Center, FontFamily::Bold);
      sx += widths[i] + 6.f;
    }
  }

  // 5. Bottom floating Mode Dock with Icons + active alarm count badge
  int activeAlarmCount = 0;
  for (const auto& a : st.alarms) {
    if (a.enabled) activeAlarmCount++;
  }

  float dockW = 720.f;
  float dockX = 640.f - dockW * 0.5f;
  ui.DrawRoundedRect(dockX, 653.f, dockW, 49.f, 16.f,
                     {0.04f, 0.08f, 0.27f, 0.36f}, {0.65f, 0.72f, 1.0f, 0.24f}, 1.2f, true, true);
  float btnW = (dockW - 18.f) / 6.0f;
  for (int i = 0; i < 6; ++i) {
    bool act = (!st.weatherOpen && static_cast<int>(st.mode) == i);
    float bx = dockX + 9.f + i * btnW;
    if (act) {
      if (!st.settings.ecoMode) {
        ui.DrawRoundedRectGlow(bx + 2.f, 658.f, btnW - 4.f, 39.f, 12.f, Rgba(theme.primary, 0.30f), 8.5f, true);
      }
      ui.DrawRoundedRectGradient(bx + 2.f, 658.f, btnW - 4.f, 39.f, 12.f,
                                 Rgba(theme.primary, 0.32f), Rgba(theme.secondary, 0.26f), false,
                                 Rgba(theme.primary, 0.75f), 1.2f, false, true);
    }

    std::string label = kModeLabels[i];
    std::string badge;
    if (i == static_cast<int>(AppMode::Alarms) && activeAlarmCount > 0) {
      badge = "(" + std::to_string(activeAlarmCount) + ")";
    }

    float lblW = ui.MeasureText(label, 13, FontFamily::Bold);
    float badgeW = badge.empty() ? 0.f : (ui.MeasureText(badge, 11, FontFamily::Display) + 4.f);
    float contentW = 16.f + 7.f + lblW + badgeW;
    float cxStart = bx + (btnW - contentW) * 0.5f;

    ColorRGBA icCol = act ? ColorRGBA{1.f, 1.f, 1.f, 1.f} : ColorRGBA{0.80f, 0.85f, 1.0f, 0.82f};
    ui.DrawIcon(kModeIcons[i], cxStart + 8.f, 677.5f, 15.f, icCol);
    ui.DrawTextEx(label, cxStart + 23.f, 682.f, 13, icCol, icCol, false, TextAlign::Left, FontFamily::Bold);
    if (!badge.empty()) {
      ColorRGBA bc = Rgba(theme.primary, 0.98f);
      ui.DrawTextEx(badge, cxStart + 23.f + lblW + 4.f, 682.f, 11, bc, bc, false, TextAlign::Left, FontFamily::Display);
    }
  }
}

// =========================================================================
// Calendar View
// =========================================================================
void RenderCalendarView(UiRenderer& ui, const AppRuntimeState& st, const std::tm& tmNow, const PaletteTheme& theme) {
  DrawLiveClockInline(ui, tmNow, st.settings.is24Hour, st.settings.showSeconds, 52.f, 92.f, 27, theme, false);
  ui.DrawTextEx("·  Lịch Vạn Niên Âm · Dương Việt Nam", 232.f, 90.f, 15,
                {0.84f, 0.88f, 1.0f, 0.84f}, {0.84f, 0.88f, 1.0f, 0.84f}, false, TextAlign::Left, FontFamily::Regular);

  bool isViewingToday = (st.calSelDay == tmNow.tm_mday &&
                         st.calSelMonth == tmNow.tm_mon + 1 &&
                         st.calSelYear == tmNow.tm_year + 1900);
  if (!isViewingToday) {
    if (!st.settings.ecoMode) {
      ui.DrawRoundedRectGlow(828.f, 67.f, 122.f, 32.f, 10.f, Rgba(theme.primary, 0.24f), 8.f, true);
    }
    ui.DrawRoundedRectGradient(828.f, 67.f, 122.f, 32.f, 10.f,
                               Rgba(theme.primary, 0.24f), Rgba(theme.secondary, 0.20f), false,
                               Rgba(theme.primary, 0.65f), 1.1f, true, false);
    ui.DrawIcon(UiIcon::RotateCcw, 845.f, 83.f, 13.f, {1, 1, 1, 0.95f});
    ui.DrawTextEx("Hôm nay [Y]", 858.f, 87.f, 12, {1, 1, 1, 0.98f}, {1, 1, 1, 0.98f}, false, TextAlign::Left, FontFamily::Bold);
  }
  ui.DrawTextEx("D-Pad chọn ngày · X sang tháng · Y hôm nay", 1228.f, 88.f, 12,
                {0.78f, 0.83f, 1.0f, 0.72f}, {0.78f, 0.83f, 1.0f, 0.72f}, false, TextAlign::Right, FontFamily::Regular);

  // Left: Monthly Calendar Card
  ui.DrawRoundedRect(52.f, 114.f, 674.f, 492.f, 22.f,
                     {0.04f, 0.08f, 0.27f, 0.32f}, {0.65f, 0.72f, 1.0f, 0.22f}, 1.2f, true, true);

  // Month Switcher Header w/ Calendar icon & ChevronLeft / ChevronRight buttons
  ui.DrawIcon(UiIcon::Calendar, 84.f, 144.f, 18.f, Rgba(theme.primary, 0.98f));
  char monthTitle[48];
  std::snprintf(monthTitle, sizeof(monthTitle), "Tháng %02d · %04d", st.calViewMonth, st.calViewYear);
  ui.DrawTextEx(monthTitle, 102.f, 150.f, 20, {1, 1, 1, 1}, {1, 1, 1, 1}, false, TextAlign::Left, FontFamily::Bold);

  ui.DrawRoundedRect(630.f, 127.f, 34.f, 34.f, 10.f, {0.04f, 0.09f, 0.30f, 0.42f}, {0.65f, 0.72f, 1.0f, 0.24f}, 1.0f);
  ui.DrawIcon(UiIcon::ChevronLeft, 647.f, 144.f, 16.f, {0.9f, 0.94f, 1.0f, 0.95f});
  ui.DrawRoundedRect(670.f, 127.f, 34.f, 34.f, 10.f, {0.04f, 0.09f, 0.30f, 0.42f}, {0.65f, 0.72f, 1.0f, 0.24f}, 1.0f);
  ui.DrawIcon(UiIcon::ChevronRight, 687.f, 144.f, 16.f, {0.9f, 0.94f, 1.0f, 0.95f});

  const char* wdHeaders[7] = {"T2", "T3", "T4", "T5", "T6", "T7", "CN"};
  float cellW = 89.f, cellH = 62.f;
  for (int c = 0; c < 7; ++c) {
    ColorRGBA wc = (c >= 5) ? Rgba(theme.primary, 0.95f) : ColorRGBA{0.78f, 0.83f, 1.0f, 0.72f};
    ui.DrawTextEx(wdHeaders[c], 76.f + c * cellW + cellW * 0.5f, 184.f, 12, wc, wc, false, TextAlign::Center, FontFamily::Bold);
  }

  int firstOffset = WeekdayMondayFirst(1, st.calViewMonth, st.calViewYear);
  int prevM = (st.calViewMonth == 1) ? 12 : st.calViewMonth - 1;
  int prevY = (st.calViewMonth == 1) ? st.calViewYear - 1 : st.calViewYear;
  int daysCurr = DaysInMonth(st.calViewYear, st.calViewMonth);
  int daysPrev = DaysInMonth(prevY, prevM);

  for (int i = 0; i < 42; ++i) {
    int r = i / 7;
    int c = i % 7;
    int d = 1, m = st.calViewMonth, y = st.calViewYear;
    bool inMonth = true;
    if (i < firstOffset) {
      d = daysPrev - (firstOffset - 1 - i);
      m = prevM;
      y = prevY;
      inMonth = false;
    } else if (i >= firstOffset + daysCurr) {
      d = i - (firstOffset + daysCurr) + 1;
      m = (st.calViewMonth == 12) ? 1 : st.calViewMonth + 1;
      y = (st.calViewMonth == 12) ? st.calViewYear + 1 : st.calViewYear;
      inMonth = false;
    } else {
      d = i - firstOffset + 1;
    }

    VietnameseLunarDate lun = GetVietnameseLunarDate(d, m, y);
    bool isSelected = (d == st.calSelDay && m == st.calSelMonth && y == st.calSelYear);
    bool isToday = (d == tmNow.tm_mday && m == tmNow.tm_mon + 1 && y == tmNow.tm_year + 1900);
    bool isWeekend = (c >= 5);
    bool isLunarSpecial = (lun.day == 1 || lun.day == 15);

    float cx = 76.f + c * cellW;
    float cy = 198.f + r * cellH;
    if (isSelected) {
      if (!st.settings.ecoMode) {
        ui.DrawRoundedRectGlow(cx + 2.f, cy + 2.f, cellW - 4.f, cellH - 4.f, 11.f,
                               Rgba(theme.primary, 0.34f), 9.0f, true);
      }
      ui.DrawRoundedRectGradient(cx + 2.f, cy + 2.f, cellW - 4.f, cellH - 4.f, 11.f,
                                 Rgba(theme.primary, 0.32f), Rgba(theme.secondary, 0.26f), false,
                                 Rgba(theme.primary, 0.90f), 1.6f, false, true);
    } else if (isToday) {
      ui.DrawRoundedRect(cx + 2.f, cy + 2.f, cellW - 4.f, cellH - 4.f, 11.f,
                         Rgba(theme.accent, 0.14f), Rgba(theme.accent, 0.65f), 1.2f);
    } else if (inMonth) {
      ui.DrawRoundedRect(cx + 2.f, cy + 2.f, cellW - 4.f, cellH - 4.f, 11.f,
                         {0.04f, 0.09f, 0.30f, 0.24f}, {0.51f, 0.55f, 0.97f, 0.12f}, 0.9f);
    }

    if (isToday) {
      ui.DrawCircle(cx + cellW - 11.f, cy + 11.f, 3.0f, Rgba(theme.accent, 0.98f), {0, 0, 0, 0}, 0.f);
    }

    char dStr[8], lStr[16];
    std::snprintf(dStr, sizeof(dStr), "%d", d);
    if (lun.day == 1) std::snprintf(lStr, sizeof(lStr), "1/%d%s", lun.month, lun.isLeap ? "N" : "");
    else std::snprintf(lStr, sizeof(lStr), "%d", lun.day);

    float alpha = inMonth ? 1.0f : 0.36f;
    ColorRGBA numCol = (inMonth && isWeekend && !isSelected)
                           ? ColorRGBA{1.0f, 0.80f, 0.84f, alpha}
                           : ColorRGBA{1.0f, 1.0f, 1.0f, alpha};
    ColorRGBA lunCol = !inMonth ? ColorRGBA{0.78f, 0.82f, 1.0f, 0.32f}
                                : (isLunarSpecial ? Rgba(theme.accent, 0.95f)
                                                  : (!lun.holidayLabel.empty() ? Rgba(theme.primary, 0.95f)
                                                                               : ColorRGBA{0.88f, 0.91f, 1.0f, 0.68f}));

    ui.DrawTextEx(dStr, cx + cellW * 0.5f, cy + 31.f, 18, numCol, numCol, false, TextAlign::Center, FontFamily::Display);
    ui.DrawTextEx(lStr, cx + cellW * 0.5f, cy + 49.f, 11, lunCol, lunCol, false, TextAlign::Center, FontFamily::Regular);
  }

  // Right: Borderless Giant Day Sheet
  VietnameseLunarDate selLun = GetVietnameseLunarDate(st.calSelDay, st.calSelMonth, st.calSelYear);
  int selSun0 = (WeekdayMondayFirst(st.calSelDay, st.calSelMonth, st.calSelYear) + 1) % 7;
  static const char* kFullDays[7] = {"CHỦ NHẬT", "THỨ HAI", "THỨ BA", "THỨ TƯ", "THỨ NĂM", "THỨ SÁU", "THỨ BẢY"};

  float rx = 992.f;
  char ymLabel[48], bigDay[8], lunLine[96], canChiLine[128];
  std::snprintf(ymLabel, sizeof(ymLabel), "Tháng %02d · %04d", st.calSelMonth, st.calSelYear);
  std::snprintf(bigDay, sizeof(bigDay), "%02d", st.calSelDay);
  std::snprintf(lunLine, sizeof(lunLine), "Âm lịch: Ngày %d tháng %d%s (%s)",
                selLun.day, selLun.month, selLun.isLeap ? " (Nhuận)" : "",
                selLun.monthLength == 30 ? "Đủ" : "Thiếu");
  std::snprintf(canChiLine, sizeof(canChiLine), "Năm %s · Tháng %s · Ngày %s",
                selLun.canChiYear.c_str(), selLun.canChiMonth.c_str(), selLun.canChiDay.c_str());

  ColorRGBA accGlow = Rgba(theme.accent, 0.72f);
  ColorRGBA primGlow = Rgba(theme.primary, 0.75f);
  ColorRGBA white{1.f, 1.f, 1.f, 1.f};

  ui.DrawTextEx(kFullDays[selSun0], rx, 178.f, 18, Rgba(theme.accent, 0.98f), Rgba(theme.accent, 0.98f),
                false, TextAlign::Center, FontFamily::Display, &accGlow, 9.f);
  ui.DrawTextEx(bigDay, rx, 336.f, 142, white, white, false, TextAlign::Center, FontFamily::Display, &primGlow, 18.f);
  ui.DrawTextEx(ymLabel, rx, 384.f, 25, white, white, false, TextAlign::Center, FontFamily::Bold);

  // Smooth fading gradient horizontal divider line (transparent -> primary -> accent -> transparent)
  {
    ColorRGBA midCol{
        (theme.primary.r + theme.accent.r) * 0.5f,
        (theme.primary.g + theme.accent.g) * 0.5f,
        (theme.primary.b + theme.accent.b) * 0.5f,
        0.88f,
    };
    ui.DrawRoundedRectGradient(rx - 140.f, 407.f, 70.f, 1.8f, 0.9f,
                               Rgba(theme.primary, 0.0f), Rgba(theme.primary, 0.80f), false, {0, 0, 0, 0}, 0.f);
    ui.DrawRoundedRectGradient(rx - 70.f, 407.f, 70.f, 1.8f, 0.0f,
                               Rgba(theme.primary, 0.80f), midCol, false, {0, 0, 0, 0}, 0.f);
    ui.DrawRoundedRectGradient(rx, 407.f, 70.f, 1.8f, 0.0f,
                               midCol, Rgba(theme.accent, 0.80f), false, {0, 0, 0, 0}, 0.f);
    ui.DrawRoundedRectGradient(rx + 70.f, 407.f, 70.f, 1.8f, 0.9f,
                               Rgba(theme.accent, 0.80f), Rgba(theme.accent, 0.0f), false, {0, 0, 0, 0}, 0.f);
  }

  ui.DrawTextEx(lunLine, rx, 444.f, 18, Rgba(theme.primary, 0.98f), white, false, TextAlign::Center, FontFamily::Bold);
  ui.DrawTextEx(canChiLine, rx, 478.f, 14, {0.90f, 0.93f, 1.0f, 0.90f}, {0.90f, 0.93f, 1.0f, 0.90f},
                false, TextAlign::Center, FontFamily::Regular);
  ui.DrawTextEx("Tiết " + selLun.tietKhi, rx, 506.f, 14, {0.84f, 0.88f, 1.0f, 0.80f}, {0.84f, 0.88f, 1.0f, 0.80f},
                false, TextAlign::Center, FontFamily::Regular);

  if (!selLun.holidayLabel.empty()) {
    float hw = ui.MeasureText(selLun.holidayLabel, 14, FontFamily::Bold) + 46.f;
    ui.DrawRoundedRectGradient(rx - hw * 0.5f, 526.f, hw, 34.f, 11.f,
                               Rgba(theme.primary, 0.25f), Rgba(theme.secondary, 0.20f), false,
                               Rgba(theme.primary, 0.72f), 1.2f, true, false);
    ui.DrawIcon(UiIcon::Sparkles, rx - hw * 0.5f + 16.f, 543.f, 14.f, Rgba(theme.accent, 0.98f));
    ui.DrawTextEx(selLun.holidayLabel, rx + 8.f, 548.f, 14, white, white, false, TextAlign::Center, FontFamily::Bold);
  }
}

// =========================================================================
// Stopwatch View (with Floor Reflection & Icon Buttons)
// =========================================================================
void RenderStopwatchView(UiRenderer& ui, const AppRuntimeState& st, uint64_t nowMs, const PaletteTheme& theme) {
  uint64_t elapsed = st.swAccumMs + (st.swRunning ? (nowMs - st.swStartMs) : 0);
  std::string mainStr, centisStr;
  bool hasHours = false;
  FormatStopwatchParts(elapsed, mainStr, centisStr, hasHours);

  bool hasLaps = !st.swLaps.empty();
  int mainSz = hasHours ? (hasLaps ? 82 : 104) : (hasLaps ? 98 : 124);
  int centisSz = hasHours ? (hasLaps ? 42 : 52) : (hasLaps ? 50 : 64);
  float baseY = hasLaps ? 230.f : 272.f;

  float mainW = ui.MeasureText(mainStr, mainSz, FontFamily::Display);
  float centisW = ui.MeasureText(centisStr, centisSz, FontFamily::Display);
  float totalW = mainW + 6.f + centisW;
  float startX = 640.f - totalW * 0.5f;

  ColorRGBA white{1.f, 1.f, 1.f, 1.f};
  ColorRGBA pGlow = Rgba(theme.primary, st.settings.ecoMode ? 0.0f : 0.85f);
  ColorRGBA aCol = Rgba(theme.accent, 1.0f);
  ColorRGBA aGlow = Rgba(theme.accent, st.settings.ecoMode ? 0.0f : 0.75f);

  ui.DrawTextEx(mainStr, startX, baseY, mainSz, white, white, true, TextAlign::Left, FontFamily::Display,
                st.settings.ecoMode ? nullptr : &pGlow, 16.f);
  ui.DrawTextEx(centisStr, startX + mainW + 6.f, baseY, centisSz, aCol, aCol, true, TextAlign::Left, FontFamily::Display,
                st.settings.ecoMode ? nullptr : &aGlow, 12.f);

  // Glossy floor reflection when no laps table is open
  if (!hasLaps && !st.settings.ecoMode) {
    ColorRGBA reflCol = Rgba(theme.primary, 0.85f);
    ui.DrawTextReflected(mainStr, startX, baseY + 12.f, mainSz, reflCol, TextAlign::Left, FontFamily::Display,
                         0.52f, 0.36f, &pGlow);
    ui.DrawTextReflected(centisStr, startX + mainW + 6.f, baseY + 12.f, centisSz, aCol, TextAlign::Left,
                         FontFamily::Display, 0.52f, 0.34f, &aGlow);
  }

  float btnY = hasLaps ? 276.f : 356.f;

  // [A] Start / Pause / Resume
  {
    float bx = 308.f, bw = 212.f, bh = 48.f;
    if (st.swRunning) {
      if (!st.settings.ecoMode) {
        ui.DrawRoundedRectGlow(bx, btnY, bw, bh, 12.f, {0.96f, 0.25f, 0.37f, 0.32f}, 11.f, true);
      }
      ui.DrawRoundedRect(bx, btnY, bw, bh, 12.f,
                         {0.88f, 0.11f, 0.28f, 0.52f}, {0.98f, 0.44f, 0.52f, 0.75f}, 1.4f, true, true);
    } else {
      if (!st.settings.ecoMode) {
        ui.DrawRoundedRectGlow(bx, btnY, bw, bh, 12.f, Rgba(theme.primary, 0.32f), 11.f, true);
      }
      ui.DrawRoundedRectGradient(bx, btnY, bw, bh, 12.f,
                                 Rgba(theme.primary, 0.38f), Rgba(theme.secondary, 0.30f), false,
                                 Rgba(theme.primary, 0.78f), 1.4f, true, true);
    }
    std::string lbl = st.swRunning ? "Tạm dừng  [A]" : (elapsed > 0 ? "Tiếp tục  [A]" : "Bắt đầu  [A]");
    ui.DrawIcon(st.swRunning ? UiIcon::Pause : UiIcon::Play, bx + 36.f, btnY + 24.f, 17.f, white);
    ui.DrawTextEx(lbl, bx + 54.f, btnY + 29.f, 15, white, white, false, TextAlign::Left, FontFamily::Bold);
  }

  // [X] Lap
  {
    float bx = 536.f, bw = 196.f, bh = 48.f;
    bool enabled = (st.swRunning || elapsed > 0);
    ui.DrawRoundedRect(bx, btnY, bw, bh, 12.f,
                       {0.04f, 0.08f, 0.27f, enabled ? 0.36f : 0.20f},
                       {0.65f, 0.72f, 1.0f, enabled ? 0.24f : 0.12f}, 1.2f, true, true);
    ColorRGBA tc = enabled ? white : ColorRGBA{0.78f, 0.82f, 1.0f, 0.45f};
    ui.DrawIcon(UiIcon::Flag, bx + 34.f, btnY + 24.f, 16.f, enabled ? Rgba(theme.accent, 0.98f) : tc);
    ui.DrawTextEx("Ghi vòng  [X]", bx + 52.f, btnY + 29.f, 15, tc, tc, false, TextAlign::Left, FontFamily::Bold);
  }

  // [Y] Reset
  {
    float bx = 748.f, bw = 196.f, bh = 48.f;
    bool enabled = (elapsed > 0 || hasLaps);
    ui.DrawRoundedRect(bx, btnY, bw, bh, 12.f,
                       {0.04f, 0.08f, 0.27f, enabled ? 0.36f : 0.20f},
                       {0.65f, 0.72f, 1.0f, enabled ? 0.24f : 0.12f}, 1.2f, true, true);
    ColorRGBA tc = enabled ? white : ColorRGBA{0.78f, 0.82f, 1.0f, 0.45f};
    ui.DrawIcon(UiIcon::RotateCcw, bx + 36.f, btnY + 24.f, 16.f, tc);
    ui.DrawTextEx("Đặt lại  [Y]", bx + 54.f, btnY + 29.f, 15, tc, tc, false, TextAlign::Left, FontFamily::Bold);
  }

  // Laps Table (only visible when laps exist, matching StopwatchView.tsx)
  if (hasLaps) {
    ui.DrawRoundedRect(300.f, 352.f, 680.f, 240.f, 18.f,
                       {0.04f, 0.08f, 0.27f, 0.36f}, {0.65f, 0.72f, 1.0f, 0.22f}, 1.2f, true, true);

    int fastestIdx = -1, slowestIdx = -1;
    if (st.swLaps.size() >= 2) {
      uint64_t minL = UINT64_MAX, maxL = 0;
      for (const auto& l : st.swLaps) {
        if (l.lapMs < minL) { minL = l.lapMs; fastestIdx = l.index; }
        if (l.lapMs > maxL) { maxL = l.lapMs; slowestIdx = l.index; }
      }
    }

    ui.SetClip(304.f, 358.f, 672.f, 228.f);
    int maxShow = 5;
    int startIdx = std::clamp(st.swLapScroll, 0, std::max(0, static_cast<int>(st.swLaps.size()) - maxShow));
    for (int i = 0; i < maxShow && (startIdx + i) < static_cast<int>(st.swLaps.size()); ++i) {
      const auto& lap = st.swLaps[startIdx + i];
      float ry = 362.f + i * 45.f;
      if (i > 0) {
        ui.DrawLine(322.f, ry - 2.f, 958.f, ry - 2.f, 1.0f, {0.51f, 0.55f, 0.97f, 0.16f});
      }
      char rowBuf[48];
      std::snprintf(rowBuf, sizeof(rowBuf), "Vòng %02d", lap.index);
      ui.DrawTextEx(rowBuf, 330.f, ry + 26.f, 15, {0.90f, 0.93f, 1.0f, 0.96f}, {0.90f, 0.93f, 1.0f, 0.96f},
                    false, TextAlign::Left, FontFamily::Bold);

      if (lap.index == fastestIdx) {
        ui.DrawTextEx("· Nhanh nhất", 412.f, ry + 26.f, 13, {0.40f, 0.92f, 0.98f, 0.95f},
                      {0.40f, 0.92f, 0.98f, 0.95f}, false, TextAlign::Left, FontFamily::Bold);
      } else if (lap.index == slowestIdx) {
        ui.DrawTextEx("· Chậm nhất", 412.f, ry + 26.f, 13, {0.99f, 0.45f, 0.55f, 0.95f},
                      {0.99f, 0.45f, 0.55f, 0.95f}, false, TextAlign::Left, FontFamily::Bold);
      }

      std::string sm, sc, tm, tc;
      bool sh = false, th = false;
      FormatStopwatchParts(lap.lapMs, sm, sc, sh);
      FormatStopwatchParts(lap.totalMs, tm, tc, th);
      ui.DrawTextEx("+" + sm + sc, 800.f, ry + 26.f, 15, Rgba(theme.primary, 0.98f),
                    Rgba(theme.primary, 0.98f), false, TextAlign::Right, FontFamily::Display);
      ui.DrawTextEx(tm + tc, 952.f, ry + 26.f, 14, {0.82f, 0.86f, 1.0f, 0.78f},
                    {0.82f, 0.86f, 1.0f, 0.78f}, false, TextAlign::Right, FontFamily::Display);
    }
    ui.ClearClip();
  }
}

// =========================================================================
// Timer View (2-Column: Left Neon Progress Ring | Right 2x2 Presets & Sound)
// =========================================================================
void RenderTimerView(UiRenderer& ui, const AppRuntimeState& st, const PaletteTheme& theme) {
  ColorRGBA white{1.f, 1.f, 1.f, 1.f};

  // --- LEFT COLUMN: Giant Circular Neon Progress Ring (cx=385, cy=345) ---
  constexpr float kCx = 385.0f;
  constexpr float kCy = 345.0f;
  constexpr float kRingR = 148.0f;

  float ratio = (st.timerTotalSec > 0)
                    ? std::clamp(static_cast<float>(st.timerRemainSec) / static_cast<float>(st.timerTotalSec), 0.0f, 1.0f)
                    : 0.0f;

  ColorRGBA ringCol = st.timerFinished ? ColorRGBA{0.98f, 0.44f, 0.52f, 1.0f} : Rgba(theme.primary, 1.0f);
  ColorRGBA ringGlow = Rgba(ringCol, st.settings.ecoMode ? 0.0f : 0.72f);

  if (!st.settings.ecoMode) {
    ui.DrawRadialGlow(kCx, kCy, 210.f, Rgba(ringCol, 0.20f), true, 2.2f);
  }
  ui.DrawCircle(kCx, kCy, kRingR, {0.03f, 0.06f, 0.21f, 0.36f}, {0.51f, 0.55f, 0.97f, 0.16f}, 9.5f);

  if (ratio > 0.002f) {
    float startA = -kPi * 0.5f;
    float endA = startA + ratio * 2.0f * kPi;
    ui.DrawArc(kCx, kCy, kRingR, 10.0f, startA, endA, ringCol, true,
               st.settings.ecoMode ? nullptr : &ringGlow, 14.0f);
    // Bright tip bead
    float tipX = kCx + std::cos(endA) * kRingR;
    float tipY = kCy + std::sin(endA) * kRingR;
    ui.DrawCircle(tipX, tipY, 5.2f, white, ringCol, 1.5f);
  }

  // Inside ring: +/- chevrons when stopped, giant MM:SS, and "Hết giờ!" badge
  if (!st.timerRunning && !st.timerFinished) {
    ui.DrawIcon(UiIcon::ChevronUp, kCx - 52.f, kCy - 66.f, 22.f, {0.72f, 0.78f, 1.0f, 0.85f});
    ui.DrawIcon(UiIcon::ChevronUp, kCx + 52.f, kCy - 66.f, 22.f, {0.72f, 0.78f, 1.0f, 0.85f});
    ui.DrawIcon(UiIcon::ChevronDown, kCx - 52.f, kCy + 64.f, 22.f, {0.72f, 0.78f, 1.0f, 0.85f});
    ui.DrawIcon(UiIcon::ChevronDown, kCx + 52.f, kCy + 64.f, 22.f, {0.72f, 0.78f, 1.0f, 0.85f});
  }

  int hrs = st.timerRemainSec / 3600;
  int m = (st.timerRemainSec % 3600) / 60;
  int s = st.timerRemainSec % 60;
  char tbuf[16];
  if (hrs > 0) std::snprintf(tbuf, sizeof(tbuf), "%02d:%02d:%02d", hrs, m, s);
  else std::snprintf(tbuf, sizeof(tbuf), "%02d:%02d", m, s);

  int timePx = (hrs > 0) ? 54 : 74;
  ColorRGBA timeTextCol = st.timerFinished ? ColorRGBA{0.99f, 0.72f, 0.76f, 1.0f} : white;
  ui.DrawTextEx(tbuf, kCx, kCy + (hrs > 0 ? 18.f : 25.f), timePx, timeTextCol, timeTextCol, true,
                TextAlign::Center, FontFamily::Display, st.settings.ecoMode ? nullptr : &ringGlow, 14.f);

  if (st.timerFinished) {
    ui.DrawIcon(UiIcon::BellRing, kCx - 38.f, kCy + 62.f, 16.f, {0.99f, 0.70f, 0.75f, 1.0f});
    ui.DrawTextEx("Hết giờ!", kCx + 12.f, kCy + 67.f, 16, {0.99f, 0.70f, 0.75f, 1.0f},
                  {0.99f, 0.70f, 0.75f, 1.0f}, false, TextAlign::Center, FontFamily::Bold);
  }

  // --- RIGHT COLUMN: Heading + 2x2 Quick Presets + Actions + Sound Selector ---
  constexpr float kRx = 610.0f;
  constexpr float kRw = 448.0f;
  ui.DrawTextEx("Đếm ngược thời gian", kRx, 212.f, 24, white, white, false, TextAlign::Left, FontFamily::Bold);
  ui.DrawTextEx("Chọn mốc nhanh hoặc dùng ↑/↓ (±1 phút) · ←/→ (±10 giây)", kRx, 236.f, 13,
                {0.82f, 0.86f, 1.0f, 0.78f}, {0.82f, 0.86f, 1.0f, 0.78f}, false, TextAlign::Left, FontFamily::Regular);

  // 2x2 Quick Presets
  static const struct { const char* label; int secs; } kPresets[4] = {
      {"1 phút", 60}, {"5 phút", 300}, {"10 phút", 600}, {"25 phút", 1500}
  };
  float pw = (kRw - 12.f) * 0.5f;
  for (int i = 0; i < 4; ++i) {
    int col = i % 2, row = i / 2;
    float px = kRx + col * (pw + 12.f);
    float py = 258.f + row * 56.f;
    bool act = (st.timerTotalSec == kPresets[i].secs && !st.timerRunning);
    if (act) {
      if (!st.settings.ecoMode) {
        ui.DrawRoundedRectGlow(px, py, pw, 46.f, 12.f, Rgba(theme.primary, 0.28f), 9.f, true);
      }
      ui.DrawRoundedRectGradient(px, py, pw, 46.f, 12.f,
                                 Rgba(theme.primary, 0.24f), Rgba(theme.secondary, 0.18f), false,
                                 Rgba(theme.primary, 0.78f), 1.3f, true, true);
    } else {
      ui.DrawRoundedRect(px, py, pw, 46.f, 12.f,
                         {0.04f, 0.08f, 0.27f, 0.34f}, {0.65f, 0.72f, 1.0f, 0.22f}, 1.1f, true, true);
    }
    ui.DrawTextEx(kPresets[i].label, px + pw * 0.5f, py + 28.f, 14, white, white, false, TextAlign::Center, FontFamily::Bold);
  }

  // Primary Action Row: [A] Start/Pause/Stop + [Y] Reset
  float ay = 376.f;
  float startW = 282.f;
  if (st.timerFinished || st.timerRunning) {
    if (!st.settings.ecoMode) {
      ui.DrawRoundedRectGlow(kRx, ay, startW, 48.f, 12.f, {0.96f, 0.25f, 0.37f, 0.32f}, 11.f, true);
    }
    ui.DrawRoundedRect(kRx, ay, startW, 48.f, 12.f,
                       {0.88f, 0.11f, 0.28f, 0.52f}, {0.98f, 0.44f, 0.52f, 0.75f}, 1.4f, true, true);
  } else {
    if (!st.settings.ecoMode) {
      ui.DrawRoundedRectGlow(kRx, ay, startW, 48.f, 12.f, Rgba(theme.primary, 0.32f), 11.f, true);
    }
    ui.DrawRoundedRectGradient(kRx, ay, startW, 48.f, 12.f,
                               Rgba(theme.primary, 0.36f), Rgba(theme.secondary, 0.28f), false,
                               Rgba(theme.primary, 0.78f), 1.4f, true, true);
  }
  UiIcon actIc = st.timerFinished ? UiIcon::BellRing : (st.timerRunning ? UiIcon::Pause : UiIcon::Play);
  const char* actLbl = st.timerFinished ? "Tắt chuông  [A]" : (st.timerRunning ? "Tạm dừng  [A]" : "Bắt đầu  [A]");
  ui.DrawIcon(actIc, kRx + 72.f, ay + 24.f, 18.f, white);
  ui.DrawTextEx(actLbl, kRx + 92.f, ay + 29.f, 15, white, white, false, TextAlign::Left, FontFamily::Bold);

  float resetX = kRx + startW + 12.f;
  float resetW = kRw - startW - 12.f;
  ui.DrawRoundedRect(resetX, ay, resetW, 48.f, 12.f,
                     {0.04f, 0.08f, 0.27f, 0.34f}, {0.65f, 0.72f, 1.0f, 0.22f}, 1.2f, true, true);
  ui.DrawIcon(UiIcon::RotateCcw, resetX + 30.f, ay + 24.f, 15.f, white);
  ui.DrawTextEx("Đặt lại  [Y]", resetX + 46.f, ay + 29.f, 14, white, white, false, TextAlign::Left, FontFamily::Bold);

  // Sound Selector Bar + Preview Button
  float sy = 438.f;
  float barW = kRw - 56.f;
  ui.DrawRoundedRect(kRx, sy, barW, 46.f, 12.f,
                     {0.04f, 0.08f, 0.27f, 0.34f}, {0.65f, 0.72f, 1.0f, 0.22f}, 1.1f, true, true);
  ui.DrawIcon(UiIcon::Music2, kRx + 22.f, sy + 23.f, 16.f, Rgba(theme.primary, 0.98f));
  ui.DrawTextEx("Chuông báo:", kRx + 38.f, sy + 28.f, 13, {0.82f, 0.87f, 1.0f, 0.85f},
                {0.82f, 0.87f, 1.0f, 0.85f}, false, TextAlign::Left, FontFamily::Regular);

  std::string sndLabel = std::string(GetAlarmSoundMeta(st.timerSound).name) + "  [X]";
  ui.DrawTextEx(sndLabel, kRx + barW - 34.f, sy + 28.f, 13, white, white, false, TextAlign::Right, FontFamily::Bold);
  ui.DrawIcon(UiIcon::ChevronDown, kRx + barW - 18.f, sy + 23.f, 15.f, {0.72f, 0.78f, 1.0f, 0.9f});

  // Sound preview square button
  ui.DrawRoundedRect(kRx + barW + 10.f, sy, 46.f, 46.f, 12.f,
                     {0.04f, 0.08f, 0.27f, 0.34f}, {0.65f, 0.72f, 1.0f, 0.22f}, 1.1f, true, true);
  ui.DrawIcon(UiIcon::Volume2, kRx + barW + 33.f, sy + 23.f, 18.f, Rgba(theme.accent, 0.98f));

  // Sound Picker Modal
  if (st.timerSoundModalOpen) {
    ui.DrawRoundedRect(0.f, 0.f, 1280.f, 720.f, 0.f, {0.01f, 0.02f, 0.08f, 0.42f}, {0, 0, 0, 0}, 0.f);
    ui.DrawRoundedRect(380.f, 135.f, 520.f, 446.f, 22.f,
                       {0.03f, 0.07f, 0.24f, 0.62f}, Rgba(theme.primary, 0.60f), 1.5f, true, true);
    ui.DrawIcon(UiIcon::Music2, 414.f, 170.f, 19.f, Rgba(theme.primary, 0.98f));
    ui.DrawTextEx("Chọn chuông đếm ngược", 432.f, 176.f, 18, white, white, false, TextAlign::Left, FontFamily::Bold);
    ui.DrawIcon(UiIcon::X, 868.f, 170.f, 18.f, {0.75f, 0.80f, 1.0f, 0.85f});

    for (int i = 0; i < static_cast<int>(AlarmSoundId::Count); ++i) {
      bool act = (static_cast<int>(st.timerSound) == i);
      bool foc = (st.timerSoundFocus == i);
      float y = 200.f + i * 62.f;
      ui.DrawRoundedRect(404.f, y, 472.f, 54.f, 12.f,
                         act ? Rgba(theme.primary, 0.24f) : ColorRGBA{0.04f, 0.09f, 0.30f, 0.34f},
                         foc ? Rgba(theme.accent, 0.95f) : (act ? Rgba(theme.primary, 0.72f) : ColorRGBA{0.51f, 0.55f, 0.97f, 0.22f}),
                         foc ? 2.0f : 1.1f);
      ui.DrawCircle(424.f, y + 27.f, 4.5f, act ? Rgba(theme.primary, 1.f) : ColorRGBA{0.51f, 0.55f, 0.97f, 0.35f},
                    {0, 0, 0, 0}, 0.f);
      const auto& meta = GetAlarmSoundMeta(static_cast<AlarmSoundId>(i));
      ui.DrawTextEx(meta.name, 440.f, y + 23.f, 14, white, white, false, TextAlign::Left, FontFamily::Bold);
      if (act) {
        float nw = ui.MeasureText(meta.name, 14, FontFamily::Bold);
        ui.DrawIcon(UiIcon::Check, 440.f + nw + 12.f, y + 18.f, 14.f, Rgba(theme.primary, 0.98f));
      }
      ui.DrawTextEx(meta.desc, 440.f, y + 41.f, 11, {0.80f, 0.84f, 1.0f, 0.74f},
                    {0.80f, 0.84f, 1.0f, 0.74f}, false, TextAlign::Left, FontFamily::Regular);

      // Nghe thử badge
      ui.DrawRoundedRect(772.f, y + 12.f, 92.f, 30.f, 9.f,
                         {0.04f, 0.09f, 0.30f, 0.50f}, {0.51f, 0.55f, 0.97f, 0.28f}, 1.0f);
      ui.DrawIcon(UiIcon::Volume2, 788.f, y + 27.f, 13.f, Rgba(theme.accent, 0.98f));
      ui.DrawTextEx("Nghe thử", 802.f, y + 31.f, 11, white, white, false, TextAlign::Left, FontFamily::Bold);
    }

    ui.DrawTextEx("↑/↓ chọn & nghe · A/B đóng", 404.f, 548.f, 12,
                  {0.80f, 0.84f, 1.0f, 0.75f}, {0.80f, 0.84f, 1.0f, 0.75f}, false, TextAlign::Left, FontFamily::Regular);
    ui.DrawRoundedRectGradient(768.f, 524.f, 108.f, 38.f, 11.f,
                               Rgba(theme.primary, 0.38f), Rgba(theme.secondary, 0.30f), false,
                               Rgba(theme.primary, 0.80f), 1.2f, false, true);
    ui.DrawTextEx("Xong [A/B]", 822.f, 548.f, 13, white, white, false, TextAlign::Center, FontFamily::Bold);
  }
}

// =========================================================================
// Alarms View
// =========================================================================
void RenderAlarmsView(UiRenderer& ui, const AppRuntimeState& st, const std::tm& tmNow, const PaletteTheme& theme) {
  ColorRGBA white{1.f, 1.f, 1.f, 1.f};
  ui.DrawIcon(UiIcon::AlarmClock, 86.f, 102.f, 24.f, Rgba(theme.primary, 0.98f));
  ui.DrawTextEx("Báo thức", 106.f, 111.f, 26, white, white, false, TextAlign::Left, FontFamily::Bold);
  ui.DrawTextEx("Âm thanh tổng hợp thập niên 80 · Tùy chỉnh lịch lặp lại", 74.f, 134.f, 13,
                {0.82f, 0.86f, 1.0f, 0.78f}, {0.82f, 0.86f, 1.0f, 0.78f}, false, TextAlign::Left, FontFamily::Regular);

  DrawLiveClockInline(ui, tmNow, st.settings.is24Hour, st.settings.showSeconds, 640.f, 124.f, 40, theme, true);

  if (!st.settings.ecoMode) {
    ui.DrawRoundedRectGlow(1002.f, 88.f, 204.f, 44.f, 12.f, Rgba(theme.primary, 0.28f), 10.f, true);
  }
  ui.DrawRoundedRectGradient(1002.f, 88.f, 204.f, 44.f, 12.f,
                             Rgba(theme.primary, 0.36f), Rgba(theme.secondary, 0.30f), false,
                             Rgba(theme.primary, 0.80f), 1.3f, true, true);
  ui.DrawIcon(UiIcon::Plus, 1025.f, 110.f, 16.f, white);
  ui.DrawTextEx("Thêm báo thức  [X]", 1042.f, 115.f, 14, white, white, false, TextAlign::Left, FontFamily::Bold);

  if (st.alarms.empty()) {
    ui.DrawRoundedRect(74.f, 174.f, 1132.f, 360.f, 20.f,
                       {0.04f, 0.08f, 0.27f, 0.34f}, {0.65f, 0.72f, 1.0f, 0.22f}, 1.2f, true, true);
    ui.DrawIcon(UiIcon::Bell, 640.f, 306.f, 40.f, Rgba(theme.primary, 0.72f));
    ui.DrawTextEx("Chưa có báo thức nào", 640.f, 364.f, 18, {0.9f, 0.94f, 1.0f, 0.92f},
                  {0.9f, 0.94f, 1.0f, 0.92f}, false, TextAlign::Center, FontFamily::Bold);
    ui.DrawTextEx("Nhấn \"Thêm báo thức\" hoặc [X] để tạo lịch hẹn mới", 640.f, 392.f, 13,
                  {0.78f, 0.82f, 1.0f, 0.72f}, {0.78f, 0.82f, 1.0f, 0.72f}, false, TextAlign::Center, FontFamily::Regular);
  } else {
    for (int i = 0; i < static_cast<int>(st.alarms.size()) && i < 6; ++i) {
      const auto& a = st.alarms[i];
      int col = i % 2, row = i / 2;
      float cx = 74.f + col * 576.f;
      float cy = 172.f + row * 126.f;
      bool foc = (st.alarmFocusIdx == i);

      if ((foc || a.enabled) && !st.settings.ecoMode) {
        ui.DrawRoundedRectGlow(cx, cy, 556.f, 112.f, 18.f,
                               foc ? Rgba(theme.accent, 0.24f) : Rgba(theme.primary, 0.18f), 9.f, true);
      }
      ColorRGBA border = foc ? Rgba(theme.accent, 0.92f)
                             : (a.enabled ? Rgba(theme.primary, 0.65f) : ColorRGBA{0.65f, 0.72f, 1.0f, 0.22f});
      ui.DrawRoundedRect(cx, cy, 556.f, 112.f, 18.f,
                         {0.04f, 0.08f, 0.27f, 0.35f}, border, foc ? 1.8f : 1.1f, true, true);

      int ah = st.settings.is24Hour ? a.hour : (a.hour % 12 == 0 ? 12 : a.hour % 12);
      char tStr[16];
      std::snprintf(tStr, sizeof(tStr), "%02d:%02d", ah, a.minute);
      float op = a.enabled ? 1.0f : 0.60f;
      ColorRGBA tGlow = Rgba(theme.primary, a.enabled ? 0.45f : 0.0f);
      ui.DrawTextEx(tStr, cx + 22.f, cy + 48.f, 34, {1, 1, 1, op}, {1, 1, 1, op}, false, TextAlign::Left,
                    FontFamily::Display, a.enabled ? &tGlow : nullptr, 8.f);
      if (!st.settings.is24Hour) {
        float tw = ui.MeasureText(tStr, 34, FontFamily::Display);
        ui.DrawTextEx(a.hour >= 12 ? "PM" : "AM", cx + 28.f + tw, cy + 48.f, 13,
                      Rgba(theme.primary, op), Rgba(theme.primary, op), false, TextAlign::Left, FontFamily::Display);
      }

      ui.DrawTextEx(a.label, cx + 22.f, cy + 74.f, 15, {0.90f, 0.94f, 1.0f, op},
                    {0.90f, 0.94f, 1.0f, op}, false, TextAlign::Left, FontFamily::Bold);

      std::string dayStr;
      int dayCount = 0;
      for (int d = 0; d < 7; ++d) {
        if (a.days[d]) {
          if (!dayStr.empty()) dayStr += ", ";
          dayStr += kDayLabels[d];
          dayCount++;
        }
      }
      if (dayCount == 0) dayStr = "Một lần";
      else if (dayCount == 7) dayStr = "Hàng ngày";

      ui.DrawTextEx(dayStr + "  ·  " + GetAlarmSoundMeta(a.sound).name, cx + 22.f, cy + 96.f, 12,
                    {0.78f, 0.83f, 1.0f, 0.76f}, {0.78f, 0.83f, 1.0f, 0.76f}, false, TextAlign::Left, FontFamily::Regular);

      // Action 0: Sound Preview icon button
      {
        bool bFoc = foc && st.alarmActionFocus == 0;
        ui.DrawRoundedRect(cx + 382.f, cy + 36.f, 40.f, 40.f, 11.f,
                           {0.04f, 0.09f, 0.30f, 0.40f},
                           bFoc ? Rgba(theme.accent, 1.f) : ColorRGBA{0.51f, 0.55f, 0.97f, 0.25f},
                           bFoc ? 2.0f : 1.0f);
        ui.DrawIcon(UiIcon::Volume2, cx + 402.f, cy + 56.f, 16.f, {0.88f, 0.92f, 1.0f, 0.95f});
      }

      // Action 1: Pill Toggle Switch
      {
        bool bFoc = foc && st.alarmActionFocus == 1;
        if (bFoc) {
          ui.DrawRoundedRect(cx + 429.f, cy + 39.f, 54.f, 34.f, 17.f, {0, 0, 0, 0}, Rgba(theme.accent, 0.98f), 2.0f);
        }
        DrawPillSwitch(ui, cx + 432.f, cy + 42.f, 48.f, 28.f, a.enabled, theme);
      }

      // Action 2: Trash icon button
      {
        bool bFoc = foc && st.alarmActionFocus == 2;
        ui.DrawRoundedRect(cx + 492.f, cy + 36.f, 40.f, 40.f, 11.f,
                           {0.04f, 0.09f, 0.30f, 0.34f},
                           bFoc ? Rgba(theme.accent, 1.f) : ColorRGBA{0.51f, 0.55f, 0.97f, 0.20f},
                           bFoc ? 2.0f : 1.0f);
        ui.DrawIcon(UiIcon::Trash2, cx + 512.f, cy + 56.f, 16.f, {0.86f, 0.72f, 0.80f, 0.88f});
      }
    }
  }

  // Create Alarm Modal
  if (st.alarmModalOpen) {
    char cbuf[32];
    int hDisp = st.settings.is24Hour ? tmNow.tm_hour : (tmNow.tm_hour % 12 == 0 ? 12 : tmNow.tm_hour % 12);
    std::snprintf(cbuf, sizeof(cbuf), "%02d:%02d:%02d%s", hDisp, tmNow.tm_min, tmNow.tm_sec,
                  st.settings.is24Hour ? "" : (tmNow.tm_hour >= 12 ? " PM" : " AM"));
    ColorRGBA glow = Rgba(theme.primary, 0.65f);

    ui.DrawRoundedRect(0.f, 0.f, 1280.f, 720.f, 0.f, {0.01f, 0.02f, 0.08f, 0.45f}, {0, 0, 0, 0}, 0.f);
    ui.DrawRoundedRect(340.f, 76.f, 600.f, 554.f, 22.f,
                       {0.03f, 0.07f, 0.24f, 0.60f}, Rgba(theme.primary, 0.65f), 1.6f, true, true);
    ui.DrawTextEx("Tạo báo thức mới", 368.f, 116.f, 20, white, white, false, TextAlign::Left, FontFamily::Bold);
    ui.DrawTextEx(cbuf, 882.f, 118.f, 24, white, white, false, TextAlign::Right, FontFamily::Display, &glow, 8.f);
    ui.DrawIcon(UiIcon::X, 906.f, 110.f, 18.f, {0.75f, 0.80f, 1.0f, 0.85f});

    // Hour / Minute
    char hBuf[16], mBuf[16];
    std::snprintf(hBuf, sizeof(hBuf), "%02dh", st.newAlarmHour);
    std::snprintf(mBuf, sizeof(mBuf), "%02dp", st.newAlarmMin);
    ui.DrawTextEx("Giờ báo thức (←→ chỉnh)", 368.f, 154.f, 12, {0.8f, 0.85f, 1.0f, 0.85f},
                  {0.8f, 0.85f, 1.0f, 0.85f}, false, TextAlign::Left, FontFamily::Regular);
    ui.DrawRoundedRect(368.f, 164.f, 125.f, 48.f, 12.f, {0.04f, 0.09f, 0.30f, 0.44f},
                       (st.newAlarmRow == 0) ? Rgba(theme.primary, 0.95f) : ColorRGBA{0.65f, 0.72f, 1.0f, 0.25f}, 1.6f);
    ui.DrawIcon(UiIcon::ChevronLeft, 386.f, 188.f, 15.f, {0.75f, 0.80f, 1.0f, 0.85f});
    ui.DrawTextEx(hBuf, 430.5f, 195.f, 19, white, white, false, TextAlign::Center, FontFamily::Display);
    ui.DrawIcon(UiIcon::ChevronRight, 474.f, 188.f, 15.f, {0.75f, 0.80f, 1.0f, 0.85f});

    ui.DrawRoundedRect(503.f, 164.f, 125.f, 48.f, 12.f, {0.04f, 0.09f, 0.30f, 0.44f},
                       (st.newAlarmRow == 1) ? Rgba(theme.primary, 0.95f) : ColorRGBA{0.65f, 0.72f, 1.0f, 0.25f}, 1.6f);
    ui.DrawIcon(UiIcon::ChevronLeft, 521.f, 188.f, 15.f, {0.75f, 0.80f, 1.0f, 0.85f});
    ui.DrawTextEx(mBuf, 565.5f, 195.f, 19, white, white, false, TextAlign::Center, FontFamily::Display);
    ui.DrawIcon(UiIcon::ChevronRight, 609.f, 188.f, 15.f, {0.75f, 0.80f, 1.0f, 0.85f});

    // Label
    ui.DrawTextEx("Nhãn nhắc nhở (←→ đổi mẫu)", 650.f, 154.f, 12, {0.8f, 0.85f, 1.0f, 0.85f},
                  {0.8f, 0.85f, 1.0f, 0.85f}, false, TextAlign::Left, FontFamily::Regular);
    ui.DrawRoundedRect(650.f, 164.f, 262.f, 48.f, 12.f, {0.04f, 0.09f, 0.30f, 0.44f},
                       (st.newAlarmRow == 2) ? Rgba(theme.primary, 0.95f) : ColorRGBA{0.65f, 0.72f, 1.0f, 0.25f}, 1.6f);
    ui.DrawIcon(UiIcon::ChevronLeft, 668.f, 188.f, 15.f, {0.75f, 0.80f, 1.0f, 0.85f});
    ui.DrawTextEx(kPresetAlarmLabels[st.newAlarmLabelIdx], 781.f, 194.f, 15, white, white, false, TextAlign::Center, FontFamily::Bold);
    ui.DrawIcon(UiIcon::ChevronRight, 894.f, 188.f, 15.f, {0.75f, 0.80f, 1.0f, 0.85f});

    // Days
    ui.DrawTextEx("Ngày lặp lại ([A] bật/tắt)", 368.f, 238.f, 12, {0.8f, 0.85f, 1.0f, 0.85f},
                  {0.8f, 0.85f, 1.0f, 0.85f}, false, TextAlign::Left, FontFamily::Regular);
    for (int d = 0; d < 7; ++d) {
      float dx = 368.f + d * 78.f;
      bool sel = st.newAlarmDays[d];
      bool foc = (st.newAlarmRow == 3 && st.newAlarmDayFocus == d);
      ui.DrawRoundedRect(dx, 248.f, 70.f, 38.f, 9.f,
                         sel ? Rgba(theme.primary, 0.34f) : ColorRGBA{0.04f, 0.09f, 0.30f, 0.35f},
                         foc ? Rgba(theme.accent, 0.98f) : (sel ? Rgba(theme.primary, 0.75f) : ColorRGBA{0.65f, 0.72f, 1.0f, 0.22f}),
                         foc ? 2.0f : 1.1f);
      ui.DrawTextEx(kDayLabels[d], dx + 35.f, 272.f, 13, white, white, false, TextAlign::Center, FontFamily::Bold);
    }

    // Sounds
    ui.DrawTextEx("Âm thanh thông báo (←→ đổi & nghe)", 368.f, 312.f, 12, {0.8f, 0.85f, 1.0f, 0.85f},
                  {0.8f, 0.85f, 1.0f, 0.85f}, false, TextAlign::Left, FontFamily::Regular);
    for (int i = 0; i < static_cast<int>(AlarmSoundId::Count); ++i) {
      float sy = 322.f + i * 44.f;
      bool act = (static_cast<int>(st.newAlarmSound) == i);
      bool foc = (st.newAlarmRow == 4 && act);
      ui.DrawRoundedRect(368.f, sy, 544.f, 38.f, 10.f,
                         act ? Rgba(theme.primary, 0.26f) : ColorRGBA{0.04f, 0.09f, 0.30f, 0.32f},
                         foc ? Rgba(theme.accent, 0.95f) : (act ? Rgba(theme.primary, 0.70f) : ColorRGBA{0.65f, 0.72f, 1.0f, 0.18f}),
                         foc ? 1.8f : 1.0f);
      ui.DrawCircle(386.f, sy + 19.f, 4.f, act ? Rgba(theme.primary, 1.f) : ColorRGBA{0.51f, 0.55f, 0.97f, 0.35f}, {0, 0, 0, 0}, 0.f);
      ui.DrawTextEx(GetAlarmSoundMeta(static_cast<AlarmSoundId>(i)).name, 400.f, sy + 24.f, 14, white, white, false, TextAlign::Left, FontFamily::Bold);
      ui.DrawIcon(UiIcon::Volume2, 842.f, sy + 19.f, 13.f, Rgba(theme.accent, 0.95f));
      ui.DrawTextEx("Nghe thử", 854.f, sy + 23.f, 11, {0.88f, 0.92f, 1.0f, 0.85f},
                    {0.88f, 0.92f, 1.0f, 0.85f}, false, TextAlign::Left, FontFamily::Regular);
    }

    // Save / Cancel
    bool cancelFoc = (st.newAlarmRow == 5 && st.newAlarmBtnFocus == 1);
    bool saveFoc = (st.newAlarmRow == 5 && st.newAlarmBtnFocus == 0);
    ui.DrawRoundedRect(640.f, 562.f, 100.f, 42.f, 10.f, {0.04f, 0.09f, 0.30f, 0.38f},
                       cancelFoc ? Rgba(theme.accent, 1.f) : ColorRGBA{0.65f, 0.72f, 1.0f, 0.25f}, cancelFoc ? 2.f : 1.f);
    ui.DrawTextEx("Hủy", 690.f, 588.f, 14, {0.9f, 0.92f, 1.0f, 0.92f}, {0.9f, 0.92f, 1.0f, 0.92f}, false, TextAlign::Center, FontFamily::Bold);

    if (!st.settings.ecoMode) {
      ui.DrawRoundedRectGlow(752.f, 562.f, 160.f, 42.f, 10.f, Rgba(theme.primary, 0.30f), 10.f, true);
    }
    ui.DrawRoundedRectGradient(752.f, 562.f, 160.f, 42.f, 10.f,
                               Rgba(theme.primary, 0.40f), Rgba(theme.secondary, 0.32f), false,
                               saveFoc ? Rgba(theme.accent, 1.f) : Rgba(theme.primary, 0.85f), saveFoc ? 2.f : 1.2f, false, true);
    ui.DrawIcon(UiIcon::Check, 772.f, 583.f, 14.f, white);
    ui.DrawTextEx("Lưu báo thức [A]", 786.f, 588.f, 13, white, white, false, TextAlign::Left, FontFamily::Bold);
  }
}

// =========================================================================
// World Clock View (3-Col Cards + Fullscreen Borderless Dot-Matrix Map + Search)
// =========================================================================
void RenderWorldClockView(UiRenderer& ui, const AppRuntimeState& st, std::time_t unixNow, const PaletteTheme& theme) {
  ColorRGBA white{1.f, 1.f, 1.f, 1.f};

  if (st.worldMapMode) {
    // 1. Floating Top Corner Controls (no dark frame around the map)
    ui.DrawRoundedRect(36.f, 68.f, 168.f, 38.f, 11.f,
                       {0.04f, 0.08f, 0.27f, 0.36f}, {0.65f, 0.72f, 1.0f, 0.24f}, 1.1f, true, true);
    ui.DrawIcon(UiIcon::ArrowLeft, 58.f, 87.f, 15.f, Rgba(theme.primary, 0.98f));
    ui.DrawTextEx("Giờ quốc tế  [B]", 74.f, 92.f, 13, white, white, false, TextAlign::Left, FontFamily::Bold);

    ui.DrawRoundedRect(1056.f, 68.f, 188.f, 38.f, 11.f,
                       {0.04f, 0.08f, 0.27f, 0.36f}, {0.65f, 0.72f, 1.0f, 0.24f}, 1.1f, true, true);
    ui.DrawIcon(UiIcon::Search, 1078.f, 87.f, 15.f, Rgba(theme.accent, 0.98f));
    ui.DrawTextEx("Tìm thành phố  [X]", 1094.f, 92.f, 13, white, white, false, TextAlign::Left, FontFamily::Bold);

    // 2. Open Continent Dot-Matrix (floats directly over SynthwaveBackdrop!)
    const auto& dots = GetWorldContinentDots();
    ColorRGBA dotCol = Rgba(theme.secondary, 0.38f);
    for (const auto& pt : dots) {
      ui.DrawCircle(pt.x, pt.y, 1.95f, dotCol, {0, 0, 0, 0}, 0.f);
    }

    if (!st.worldCatalog.empty()) {
      int selIdx = std::clamp(st.worldMapCatalogIdx, 0, static_cast<int>(st.worldCatalog.size()) - 1);
      const auto& selCity = st.worldCatalog[selIdx];
      Vec2 selPos = ProjectWorldMap(selCity.lng, selCity.lat);

      // Radar crosshair guides
      ColorRGBA guideCol = Rgba(theme.accent, 0.22f);
      for (float gy = 84.f; gy < 530.f; gy += 12.f) {
        ui.DrawLine(selPos.x, gy, selPos.x, std::min(532.f, gy + 5.f), 1.1f, guideCol);
      }
      for (float gx = 72.f; gx < 1206.f; gx += 12.f) {
        ui.DrawLine(gx, selPos.y, std::min(1208.f, gx + 5.f), selPos.y, 1.1f, guideCol);
      }

      // Radial aura on selected city
      if (!st.settings.ecoMode) {
        ui.DrawRadialGlow(selPos.x, selPos.y, 44.f, Rgba(theme.primary, 0.65f), true, 1.9f);
      }

      // City beacons
      float pingFrac = std::fmod(st.uiTimeSec * 0.85f, 1.0f);
      for (int i = 0; i < static_cast<int>(st.worldCatalog.size()); ++i) {
        const auto& c = st.worldCatalog[i];
        Vec2 pos = ProjectWorldMap(c.lng, c.lat);
        bool isSel = (i == selIdx);
        bool isAdded = false;
        for (const auto& added : st.worldCities) {
          if (added.id == c.id) { isAdded = true; break; }
        }

        ColorRGBA dotFill = isSel ? white : (isAdded ? ColorRGBA{0.20f, 0.83f, 0.60f, 1.f} : Rgba(theme.primary, 0.96f));
        ColorRGBA ringCol = isSel ? Rgba(theme.primary, 1.f) : Rgba(theme.accent, 0.45f);

        if (isSel && !st.settings.ecoMode) {
          float pr = 10.f + pingFrac * 22.f;
          ui.DrawCircle(pos.x, pos.y, pr, {0, 0, 0, 0}, Rgba(theme.primary, (1.0f - pingFrac) * 0.85f), 2.0f);
        } else if (!isAdded) {
          ui.DrawCircle(pos.x, pos.y, 7.2f, {0, 0, 0, 0}, ringCol, 1.1f);
        }

        ui.DrawCircle(pos.x, pos.y, isSel ? 7.2f : 4.0f, dotFill, ringCol, isSel ? 2.4f : 1.1f);
      }

      // Floating Frosted-Glass Tooltip above (or below) selected pin
      std::string selTime, selPer, selDate, selOff;
      bool selDay = true;
      FormatCityTime(unixNow, selCity.utcOffsetMinutes, st.settings.is24Hour,
                     selTime, selPer, selDate, selOff, selDay);
      std::string tipName = selCity.name;
      float tw1 = ui.MeasureText(tipName, 14, FontFamily::Bold);
      float tw2 = ui.MeasureText(selTime, 13, FontFamily::Display);
      float boxW = tw1 + tw2 + 34.f;
      float boxX = std::clamp(selPos.x - boxW * 0.5f, 40.f, 1240.f - boxW);
      bool placeBelow = (selPos.y < 142.f);
      float boxY = placeBelow ? (selPos.y + 18.f) : (selPos.y - 48.f);

      ui.DrawRoundedRect(boxX, boxY, boxW, 30.f, 10.f,
                         {0.04f, 0.08f, 0.27f, 0.46f}, Rgba(theme.primary, 0.60f), 1.2f, true, true);
      ui.DrawTextEx(tipName, boxX + 12.f, boxY + 20.f, 14, white, white, false, TextAlign::Left, FontFamily::Bold);
      ui.DrawTextEx(selTime, boxX + boxW - 12.f, boxY + 20.f, 13, Rgba(theme.primary, 0.98f),
                    Rgba(theme.primary, 0.98f), false, TextAlign::Right, FontFamily::Display);

      // Compact Floating Add-City Action Pill at Bottom
      float px = 290.f, py = 548.f, pw = 700.f, ph = 64.f;
      ui.DrawRoundedRect(px, py, pw, ph, 16.f,
                         {0.04f, 0.08f, 0.27f, 0.40f}, {0.65f, 0.72f, 1.0f, 0.24f}, 1.2f, true, true);
      ui.DrawRoundedRect(px + 14.f, py + 13.f, 38.f, 38.f, 11.f,
                         Rgba(theme.primary, 0.20f), Rgba(theme.primary, 0.55f), 1.0f);
      ui.DrawIcon(UiIcon::MapPin, px + 33.f, py + 32.f, 17.f, Rgba(theme.primary, 0.98f));

      ui.DrawTextEx(selCity.name + "  ·  " + selCity.country, px + 66.f, py + 28.f, 16, white, white,
                    false, TextAlign::Left, FontFamily::Bold);
      ui.DrawTextEx(selOff + "  ·  " + selDate, px + 66.f, py + 49.f, 12, {0.82f, 0.86f, 1.0f, 0.80f},
                    {0.82f, 0.86f, 1.0f, 0.80f}, false, TextAlign::Left, FontFamily::Regular);

      ColorRGBA tg = Rgba(theme.primary, 0.65f);
      ui.DrawTextEx(selTime + (selPer.empty() ? "" : (" " + selPer)), px + pw - 166.f, py + 41.f, 26,
                    white, white, false, TextAlign::Right, FontFamily::Display, &tg, 8.f);

      bool selAdded = false;
      for (const auto& c : st.worldCities) {
        if (c.id == selCity.id) { selAdded = true; break; }
      }
      if (selAdded) {
        ui.DrawRoundedRect(px + pw - 148.f, py + 12.f, 134.f, 40.f, 11.f,
                           {0.06f, 0.44f, 0.34f, 0.30f}, {0.25f, 0.90f, 0.65f, 0.50f}, 1.1f);
        ui.DrawIcon(UiIcon::Check, px + pw - 126.f, py + 32.f, 14.f, {0.65f, 0.96f, 0.80f, 1.f});
        ui.DrawTextEx("Đã thêm", px + pw - 110.f, py + 36.f, 13, {0.65f, 0.96f, 0.80f, 1.f},
                      {0.65f, 0.96f, 0.80f, 1.f}, false, TextAlign::Left, FontFamily::Bold);
      } else {
        if (!st.settings.ecoMode) {
          ui.DrawRoundedRectGlow(px + pw - 148.f, py + 12.f, 134.f, 40.f, 11.f, Rgba(theme.primary, 0.28f), 9.f, true);
        }
        ui.DrawRoundedRectGradient(px + pw - 148.f, py + 12.f, 134.f, 40.f, 11.f,
                                   Rgba(theme.primary, 0.38f), Rgba(theme.secondary, 0.30f), false,
                                   Rgba(theme.primary, 0.82f), 1.3f, false, true);
        ui.DrawIcon(UiIcon::Plus, px + pw - 126.f, py + 32.f, 14.f, white);
        ui.DrawTextEx("Thêm  [A]", px + pw - 108.f, py + 36.f, 13, white, white, false, TextAlign::Left, FontFamily::Bold);
      }
    }

    // 3. Catalog / Region Filter Modal (toggled via [X] from Map)
    if (st.worldCatalogModalOpen) {
      ui.DrawRoundedRect(0.f, 0.f, 1280.f, 720.f, 0.f, {0.01f, 0.02f, 0.08f, 0.45f}, {0, 0, 0, 0}, 0.f);
      ui.DrawRoundedRect(290.f, 96.f, 700.f, 514.f, 22.f,
                         {0.03f, 0.07f, 0.24f, 0.64f}, Rgba(theme.primary, 0.62f), 1.5f, true, true);
      ui.DrawIcon(UiIcon::Search, 324.f, 130.f, 18.f, Rgba(theme.primary, 0.98f));
      ui.DrawTextEx("Chọn thành phố / Múi giờ", 342.f, 136.f, 18, white, white, false, TextAlign::Left, FontFamily::Bold);
      ui.DrawIcon(UiIcon::X, 958.f, 130.f, 18.f, {0.75f, 0.80f, 1.0f, 0.85f});

      // Region tabs (←/→ switch)
      static const char* kRegLabels[6] = {"Tất cả", "Châu Á", "Châu Âu", "Châu Phi", "Châu Mỹ", "Đại Dương"};
      float tx = 314.f;
      for (int r = 0; r < 6; ++r) {
        float tw = ui.MeasureText(kRegLabels[r], 12, FontFamily::Bold) + 22.f;
        bool act = (st.worldRegionTab == r);
        ui.DrawRoundedRect(tx, 158.f, tw, 32.f, 9.f,
                           act ? Rgba(theme.primary, 0.34f) : ColorRGBA{0.04f, 0.09f, 0.30f, 0.38f},
                           act ? Rgba(theme.primary, 0.85f) : ColorRGBA{0.51f, 0.55f, 0.97f, 0.20f}, 1.1f);
        ui.DrawTextEx(kRegLabels[r], tx + tw * 0.5f, 179.f, 12, white, white, false, TextAlign::Center, FontFamily::Bold);
        tx += tw + 8.f;
      }

      auto indices = GetFilteredWorldCatalogIndices(st);
      if (indices.empty()) {
        ui.DrawTextEx("Tất cả thành phố trong khu vực này đã được thêm", 640.f, 360.f, 15,
                      {0.82f, 0.86f, 1.0f, 0.78f}, {0.82f, 0.86f, 1.0f, 0.78f}, false, TextAlign::Center, FontFamily::Regular);
      } else {
        int focus = std::clamp(st.worldCatalogFocusIdx, 0, static_cast<int>(indices.size()) - 1);
        int maxVis = 7;
        int start = std::clamp(focus - 3, 0, std::max(0, static_cast<int>(indices.size()) - maxVis));
        for (int row = 0; row < maxVis && (start + row) < static_cast<int>(indices.size()); ++row) {
          int cIdx = indices[start + row];
          const auto& c = st.worldCatalog[cIdx];
          bool isFoc = (start + row == focus);
          float ry = 204.f + row * 52.f;
          ui.DrawRoundedRect(314.f, ry, 652.f, 44.f, 11.f,
                             isFoc ? Rgba(theme.primary, 0.24f) : ColorRGBA{0.04f, 0.09f, 0.30f, 0.34f},
                             isFoc ? Rgba(theme.accent, 0.92f) : ColorRGBA{0.51f, 0.55f, 0.97f, 0.18f},
                             isFoc ? 1.8f : 1.0f);
          ui.DrawTextEx(c.name, 332.f, ry + 20.f, 14, white, white, false, TextAlign::Left, FontFamily::Bold);
          ui.DrawTextEx(c.country, 332.f, ry + 36.f, 11, {0.78f, 0.83f, 1.0f, 0.72f},
                        {0.78f, 0.83f, 1.0f, 0.72f}, false, TextAlign::Left, FontFamily::Regular);

          std::string ct, cp, cd, co;
          bool cday = true;
          FormatCityTime(unixNow, c.utcOffsetMinutes, st.settings.is24Hour, ct, cp, cd, co, cday);
          ui.DrawTextEx(ct + (cp.empty() ? "" : (" " + cp)), 948.f, ry + 27.f, 15,
                        Rgba(theme.primary, 0.98f), Rgba(theme.primary, 0.98f), false, TextAlign::Right, FontFamily::Display);
        }
      }

      ui.DrawTextEx("←/→ đổi châu lục · ↑/↓ chọn thành phố · A thêm · B đóng", 640.f, 592.f, 12,
                    {0.80f, 0.84f, 1.0f, 0.76f}, {0.80f, 0.84f, 1.0f, 0.76f}, false, TextAlign::Center, FontFamily::Regular);
    }
    return;
  }

  // List Subview (3-column cards matching WorldClockView.tsx)
  ui.DrawIcon(UiIcon::Globe, 72.f, 102.f, 23.f, Rgba(theme.primary, 0.98f));
  ui.DrawTextEx("Giờ quốc tế", 92.f, 110.f, 26, white, white, false, TextAlign::Left, FontFamily::Bold);
  ui.DrawTextEx("Theo dõi đồng thời nhiều múi giờ tùy chỉnh · X mở Bản đồ thế giới · Y xóa", 60.f, 134.f, 13,
                {0.82f, 0.86f, 1.0f, 0.78f}, {0.82f, 0.86f, 1.0f, 0.78f}, false, TextAlign::Left, FontFamily::Regular);

  if (!st.settings.ecoMode) {
    ui.DrawRoundedRectGlow(1014.f, 88.f, 206.f, 44.f, 12.f, Rgba(theme.primary, 0.28f), 10.f, true);
  }
  ui.DrawRoundedRectGradient(1014.f, 88.f, 206.f, 44.f, 12.f,
                             Rgba(theme.primary, 0.36f), Rgba(theme.secondary, 0.30f), false,
                             Rgba(theme.primary, 0.82f), 1.3f, true, true);
  ui.DrawIcon(UiIcon::Plus, 1038.f, 110.f, 16.f, white);
  ui.DrawTextEx("Thêm múi giờ  [X]", 1054.f, 115.f, 14, white, white, false, TextAlign::Left, FontFamily::Bold);

  if (st.worldCities.empty()) {
    ui.DrawRoundedRect(60.f, 174.f, 1160.f, 360.f, 20.f,
                       {0.04f, 0.08f, 0.27f, 0.34f}, {0.65f, 0.72f, 1.0f, 0.22f}, 1.2f, true, true);
    ui.DrawIcon(UiIcon::Globe, 640.f, 310.f, 42.f, Rgba(theme.accent, 0.78f));
    ui.DrawTextEx("Chưa có múi giờ quốc tế nào", 640.f, 372.f, 18, white, white, false, TextAlign::Center, FontFamily::Bold);
  } else {
    for (int i = 0; i < static_cast<int>(st.worldCities.size()) && i < 6; ++i) {
      const auto& c = st.worldCities[i];
      int col = i % 3, row = i / 3;
      float cx = 60.f + col * 392.f;
      float cy = 172.f + row * 184.f;
      bool foc = (st.worldFocusIdx == i);

      if (foc && !st.settings.ecoMode) {
        ui.DrawRoundedRectGlow(cx, cy, 376.f, 166.f, 18.f, Rgba(theme.accent, 0.24f), 9.f, true);
      }
      ui.DrawRoundedRect(cx, cy, 376.f, 166.f, 18.f,
                         {0.04f, 0.08f, 0.27f, 0.35f},
                         foc ? Rgba(theme.accent, 0.90f) : ColorRGBA{0.65f, 0.72f, 1.0f, 0.22f},
                         foc ? 1.8f : 1.1f, true, true);

      std::string tStr, pStr, dStr, offStr;
      bool isDay = true;
      FormatCityTime(unixNow, c.utcOffsetMinutes, st.settings.is24Hour, tStr, pStr, dStr, offStr, isDay);

      if (isDay) {
        ui.DrawIcon(UiIcon::Sun, cx + 30.f, cy + 32.f, 19.f, {0.99f, 0.83f, 0.30f, 1.f});
      } else {
        ui.DrawIcon(UiIcon::Moon, cx + 30.f, cy + 32.f, 18.f, Rgba(theme.accent, 0.98f));
      }

      ui.DrawTextEx(c.name, cx + 48.f, cy + 38.f, 18, white, white, false, TextAlign::Left, FontFamily::Bold);
      ui.DrawTextEx(c.country + "  ·  " + offStr, cx + 22.f, cy + 62.f, 12,
                    {0.82f, 0.86f, 1.0f, 0.78f}, {0.82f, 0.86f, 1.0f, 0.78f}, false, TextAlign::Left, FontFamily::Regular);

      // Trash button top-right
      ui.DrawIcon(UiIcon::Trash2, cx + 346.f, cy + 32.f, 15.f, {0.72f, 0.78f, 0.98f, 0.58f});

      ColorRGBA pGlow = Rgba(theme.primary, st.settings.ecoMode ? 0.0f : 0.45f);
      ui.DrawTextEx(tStr, cx + 22.f, cy + 136.f, 44, white, white, false, TextAlign::Left, FontFamily::Display,
                    st.settings.ecoMode ? nullptr : &pGlow, 10.f);
      if (!pStr.empty()) {
        float tw = ui.MeasureText(tStr, 44, FontFamily::Display);
        ui.DrawTextEx(pStr, cx + 28.f + tw, cy + 136.f, 14, Rgba(theme.primary, 0.98f),
                      Rgba(theme.primary, 0.98f), false, TextAlign::Left, FontFamily::Display);
      }
      ui.DrawTextEx(dStr, cx + 354.f, cy + 134.f, 13, {0.85f, 0.89f, 1.0f, 0.82f},
                    {0.85f, 0.89f, 1.0f, 0.82f}, false, TextAlign::Right, FontFamily::Regular);
    }
  }
}

// =========================================================================
// Transparent Full-Screen Weather View
// =========================================================================
void RenderWeatherView(UiRenderer& ui, const AppRuntimeState& st, const PaletteTheme& theme) {
  WeatherData wd = st.weatherClient.CurrentData();
  ColorRGBA white{1.f, 1.f, 1.f, 1.f};

  // Top Transparent Header Bar
  ui.DrawRoundedRect(54.f, 64.f, 146.f, 38.f, 11.f,
                     {0.04f, 0.08f, 0.27f, 0.34f}, {0.65f, 0.72f, 1.0f, 0.22f}, 1.1f, true, true);
  ui.DrawIcon(UiIcon::ArrowLeft, 76.f, 83.f, 15.f, Rgba(theme.primary, 0.98f));
  ui.DrawTextEx("Quay lại  [B]", 90.f, 88.f, 13, white, white, false, TextAlign::Left, FontFamily::Bold);

  ui.DrawIcon(UiIcon::MapPin, 224.f, 83.f, 16.f, Rgba(theme.accent, 0.98f));
  std::string locTitle = st.weatherLoc.name + (st.weatherLoc.country.empty() ? "" : (" · " + st.weatherLoc.country));
  ui.DrawTextEx(locTitle, 240.f, 89.f, 19, white, white, false, TextAlign::Left, FontFamily::Bold);

  ui.DrawRoundedRect(956.f, 64.f, 136.f, 38.f, 11.f,
                     {0.04f, 0.08f, 0.27f, 0.34f}, {0.65f, 0.72f, 1.0f, 0.22f}, 1.1f, true, true);
  ui.DrawIcon(UiIcon::RefreshCw, 976.f, 83.f, 15.f, {0.9f, 0.94f, 1.0f, 0.95f});
  ui.DrawTextEx("Cập nhật [Y]", 990.f, 88.f, 12, white, white, false, TextAlign::Left, FontFamily::Bold);

  if (!st.settings.ecoMode) {
    ui.DrawRoundedRectGlow(1102.f, 64.f, 124.f, 38.f, 11.f, Rgba(theme.primary, 0.26f), 9.f, true);
  }
  ui.DrawRoundedRectGradient(1102.f, 64.f, 124.f, 38.f, 11.f,
                             Rgba(theme.primary, 0.35f), Rgba(theme.secondary, 0.28f), false,
                             Rgba(theme.primary, 0.78f), 1.2f, true, true);
  ui.DrawIcon(UiIcon::MapPin, 1122.f, 83.f, 15.f, white);
  ui.DrawTextEx("Vị trí  [X]", 1136.f, 88.f, 13, white, white, false, TextAlign::Left, FontFamily::Bold);

  // Center Hero Weather (transparent over backdrop)
  if (wd.valid) {
    UiIcon wIc = ui.MapWmoToIcon(wd.weatherCode, wd.isDay);
    ColorRGBA icCol = WeatherIconColor(wIc);
    ColorRGBA accGlow = Rgba(theme.accent, 0.45f);
    if (!st.settings.ecoMode) {
      ui.DrawRadialGlow(418.f, 232.f, 110.f, Rgba(icCol, 0.22f), true, 2.0f);
    }
    ui.DrawIcon(wIc, 418.f, 232.f, 116.f, icCol, &accGlow);

    char tempStr[16];
    std::snprintf(tempStr, sizeof(tempStr), "%d°C", wd.temperature);
    ColorRGBA pGlow = Rgba(theme.primary, 0.55f);
    ui.DrawTextEx(tempStr, 520.f, 252.f, 94, white, white, false, TextAlign::Left, FontFamily::Display,
                  st.settings.ecoMode ? nullptr : &pGlow, 16.f);
    ui.DrawTextEx(MapWmoCodeLabel(wd.weatherCode), 522.f, 288.f, 22,
                  Rgba(theme.primary, 0.98f), Rgba(theme.primary, 0.98f), false, TextAlign::Left, FontFamily::Bold);

    char feelStr[48], humStr[32], windStr[32];
    std::snprintf(feelStr, sizeof(feelStr), "Cảm giác như %d°C", wd.apparentTemperature);
    std::snprintf(humStr, sizeof(humStr), "Độ ẩm %d%%", wd.humidity);
    std::snprintf(windStr, sizeof(windStr), "Gió %d km/h", wd.windSpeed);

    ui.DrawTextEx(feelStr, 522.f, 320.f, 14, {0.94f, 0.96f, 1.0f, 0.92f}, {0.94f, 0.96f, 1.0f, 0.92f},
                  false, TextAlign::Left, FontFamily::Regular);
    float fw = ui.MeasureText(feelStr, 14, FontFamily::Regular);
    ui.DrawIcon(UiIcon::Droplets, 522.f + fw + 22.f, 315.f, 15.f, Rgba(theme.accent, 0.98f));
    ui.DrawTextEx(humStr, 522.f + fw + 35.f, 320.f, 14, {0.94f, 0.96f, 1.0f, 0.92f}, {0.94f, 0.96f, 1.0f, 0.92f},
                  false, TextAlign::Left, FontFamily::Regular);
    float hw = ui.MeasureText(humStr, 14, FontFamily::Regular);
    ui.DrawIcon(UiIcon::Wind, 522.f + fw + 56.f + hw, 315.f, 15.f, Rgba(theme.secondary, 0.98f));
    ui.DrawTextEx(windStr, 522.f + fw + 70.f + hw, 320.f, 14, {0.94f, 0.96f, 1.0f, 0.92f}, {0.94f, 0.96f, 1.0f, 0.92f},
                  false, TextAlign::Left, FontFamily::Regular);

    // Bottom 5-Day Forecast Strip
    ui.DrawTextEx("Dự báo 5 ngày tới", 54.f, 386.f, 13, {0.88f, 0.92f, 1.0f, 0.88f},
                  {0.88f, 0.92f, 1.0f, 0.88f}, false, TextAlign::Left, FontFamily::Bold);
    ui.DrawTextEx("Nhấn [X] hoặc nút Vị trí để đổi thành phố", 1226.f, 386.f, 11,
                  {0.80f, 0.85f, 1.0f, 0.72f}, {0.80f, 0.85f, 1.0f, 0.72f}, false, TextAlign::Right, FontFamily::Regular);

    int cnt = std::min(5, static_cast<int>(wd.daily.size()));
    int wMin = 999, wMax = -999;
    for (int i = 0; i < cnt; ++i) {
      wMin = std::min(wMin, wd.daily[i].tempMin);
      wMax = std::max(wMax, wd.daily[i].tempMax);
    }
    int span = std::max(1, wMax - wMin);

    for (int i = 0; i < cnt; ++i) {
      float fx = 54.f + i * 238.f;
      float fwCard = 220.f;
      if (i == 0 && !st.settings.ecoMode) {
        ui.DrawRoundedRectGlow(fx, 400.f, fwCard, 200.f, 18.f, Rgba(theme.primary, 0.22f), 10.f, true);
      }
      ui.DrawRoundedRect(fx, 400.f, fwCard, 200.f, 18.f,
                         i == 0 ? Rgba(theme.primary, 0.14f) : ColorRGBA{0.04f, 0.08f, 0.27f, 0.34f},
                         i == 0 ? Rgba(theme.primary, 0.62f) : ColorRGBA{0.65f, 0.72f, 1.0f, 0.22f},
                         1.2f, true, true);
      std::string dayLbl, dateLbl;
      FormatForecastDate(wd.daily[i].date, i, dayLbl, dateLbl);
      ui.DrawTextEx(dayLbl, fx + fwCard * 0.5f, 430.f, 15, white, white, false, TextAlign::Center, FontFamily::Bold);
      ui.DrawTextEx(dateLbl, fx + fwCard * 0.5f, 450.f, 12, {0.78f, 0.83f, 1.0f, 0.72f},
                    {0.78f, 0.83f, 1.0f, 0.72f}, false, TextAlign::Center, FontFamily::Regular);

      UiIcon dIc = ui.MapWmoToIcon(wd.daily[i].weatherCode, true);
      ui.DrawIcon(dIc, fx + fwCard * 0.5f, 488.f, 36.f, WeatherIconColor(dIc));

      ui.DrawTextEx(MapWmoCodeLabel(wd.daily[i].weatherCode), fx + fwCard * 0.5f, 526.f, 12,
                    {0.88f, 0.92f, 1.0f, 0.88f}, {0.88f, 0.92f, 1.0f, 0.88f}, false, TextAlign::Center, FontFamily::Regular);

      char minStr[12], maxStr[12];
      std::snprintf(minStr, sizeof(minStr), "%d°", wd.daily[i].tempMin);
      std::snprintf(maxStr, sizeof(maxStr), "%d°", wd.daily[i].tempMax);
      ui.DrawTextEx(minStr, fx + 20.f, 560.f, 15, {0.80f, 0.85f, 1.0f, 0.82f},
                    {0.80f, 0.85f, 1.0f, 0.82f}, false, TextAlign::Left, FontFamily::Display);
      ui.DrawTextEx(maxStr, fx + fwCard - 20.f, 560.f, 15, white, white, false, TextAlign::Right, FontFamily::Display);

      // Gradient temp range bar
      float barX = fx + 20.f, barW = fwCard - 40.f;
      ui.DrawRoundedRect(barX, 574.f, barW, 6.f, 3.f, {0.06f, 0.08f, 0.25f, 0.65f}, {0, 0, 0, 0}, 0.f);
      float lp = static_cast<float>(wd.daily[i].tempMin - wMin) / static_cast<float>(span);
      float wp = std::max(0.16f, static_cast<float>(wd.daily[i].tempMax - wd.daily[i].tempMin) / static_cast<float>(span));
      lp = std::min(0.84f, lp);
      wp = std::min(1.0f - lp, wp);
      ui.DrawRoundedRectGradient(barX + barW * lp, 574.f, barW * wp, 6.f, 3.f,
                                 Rgba(theme.accent, 0.98f), Rgba(theme.primary, 0.98f), false,
                                 {0, 0, 0, 0}, 0.f);
    }
  } else {
    ui.DrawIcon(UiIcon::CloudSun, 640.f, 260.f, 74.f, Rgba(theme.primary, 0.88f));
    ui.DrawTextEx(st.weatherClient.IsLoading() ? "Đang tải dữ liệu thời tiết..." : "Chưa có dữ liệu thời tiết · Nhấn Y để thử lại",
                  640.f, 342.f, 20, {0.90f, 0.94f, 1.0f, 0.88f}, {0.90f, 0.94f, 1.0f, 0.88f},
                  false, TextAlign::Center, FontFamily::Bold);
  }

  if (st.weatherCityPickerOpen) {
    auto presets = PresetWeatherCities();
    ui.DrawRoundedRect(0.f, 0.f, 1280.f, 720.f, 0.f, {0.01f, 0.02f, 0.08f, 0.45f}, {0, 0, 0, 0}, 0.f);
    ui.DrawRoundedRect(405.f, 145.f, 470.f, 420.f, 20.f,
                       {0.03f, 0.07f, 0.24f, 0.65f}, Rgba(theme.primary, 0.65f), 1.6f, true, true);
    ui.DrawIcon(UiIcon::MapPin, 434.f, 180.f, 17.f, Rgba(theme.primary, 0.98f));
    ui.DrawTextEx("Chọn vị trí thời tiết", 452.f, 186.f, 17, white, white, false, TextAlign::Left, FontFamily::Bold);
    ui.DrawIcon(UiIcon::X, 845.f, 180.f, 17.f, {0.75f, 0.80f, 1.0f, 0.85f});
    for (int i = 0; i < static_cast<int>(presets.size()); ++i) {
      float py = 216.f + i * 52.f;
      bool foc = (st.weatherCityFocusIdx == i);
      ui.DrawRoundedRect(430.f, py, 420.f, 44.f, 11.f,
                         foc ? Rgba(theme.primary, 0.28f) : ColorRGBA{0.04f, 0.09f, 0.30f, 0.36f},
                         foc ? Rgba(theme.accent, 0.95f) : ColorRGBA{0.65f, 0.72f, 1.0f, 0.20f}, foc ? 1.8f : 1.0f);
      ui.DrawTextEx(presets[i].name, 450.f, py + 27.f, 15, white, white, false, TextAlign::Left, FontFamily::Bold);
      ui.DrawTextEx(presets[i].country, 832.f, py + 27.f, 12, {0.78f, 0.83f, 1.0f, 0.75f},
                    {0.78f, 0.83f, 1.0f, 0.75f}, false, TextAlign::Right, FontFamily::Regular);
    }
    ui.DrawTextEx("↑/↓ chọn vị trí · A xác nhận · B đóng", 640.f, 548.f, 12,
                  {0.80f, 0.85f, 1.0f, 0.76f}, {0.80f, 0.85f, 1.0f, 0.76f}, false, TextAlign::Center, FontFamily::Regular);
  }
}

// =========================================================================
// Settings Drawer (1:1 Grid Parity with SettingsDrawer.tsx)
// =========================================================================
void RenderSettingsDrawer(UiRenderer& ui, const AppRuntimeState& st, const PaletteTheme& theme) {
  if (!st.settingsOpen) return;
  ColorRGBA white{1.f, 1.f, 1.f, 1.f};

  ui.DrawRoundedRect(0.f, 0.f, 1280.f, 720.f, 0.f, {0.01f, 0.02f, 0.08f, 0.38f}, {0, 0, 0, 0}, 0.f);
  ui.DrawRoundedRect(812.f, 0.f, 468.f, 720.f, 0.f,
                     {0.03f, 0.07f, 0.24f, 0.56f}, Rgba(theme.primary, 0.55f), 1.4f, true, true);

  ui.DrawTextEx("Menu chính & Tùy chỉnh", 832.f, 38.f, 19, white, white, false, TextAlign::Left, FontFamily::Bold);
  ui.DrawTextEx("D-Pad chọn · A xác nhận · B/START đóng", 832.f, 58.f, 11,
                {0.78f, 0.83f, 1.0f, 0.76f}, {0.78f, 0.83f, 1.0f, 0.76f}, false, TextAlign::Left, FontFamily::Regular);
  ui.DrawRoundedRect(1224.f, 18.f, 34.f, 34.f, 10.f, {0.04f, 0.09f, 0.30f, 0.34f}, {0.65f, 0.72f, 1.0f, 0.2f}, 1.0f);
  ui.DrawIcon(UiIcon::X, 1241.f, 35.f, 16.f, {0.86f, 0.90f, 1.0f, 0.92f});
  ui.DrawLine(832.f, 72.f, 1260.f, 72.f, 1.0f, {0.51f, 0.55f, 0.97f, 0.22f});

  ui.SetClip(818.f, 78.f, 456.f, 636.f);
  float scrollY = static_cast<float>(st.settingsScrollY);

  auto drawSecHeader = [&](float unY, UiIcon ic, const std::string& hdr) {
    float y = unY - scrollY;
    ui.DrawIcon(ic, 840.f, y - 8.f, 15.f, Rgba(theme.primary, 0.98f));
    ui.DrawTextEx(hdr, 854.f, y - 3.f, 12, {0.86f, 0.90f, 1.0f, 0.88f},
                  {0.86f, 0.90f, 1.0f, 0.88f}, false, TextAlign::Left, FontFamily::Bold);
  };

  auto drawCardBox = [&](int idx, const RectF& b, bool active) {
    float sy = b.y - scrollY;
    bool foc = (st.settingsFocusIdx == idx);
    ColorRGBA fill = active ? Rgba(theme.primary, 0.26f) : ColorRGBA{0.04f, 0.09f, 0.30f, 0.34f};
    ColorRGBA border = foc ? ColorRGBA{1.f, 1.f, 1.f, 0.94f}
                           : (active ? Rgba(theme.primary, 0.80f) : ColorRGBA{0.51f, 0.55f, 0.97f, 0.22f});
    ui.DrawRoundedRect(b.x, sy, b.w, b.h, 11.f, fill, border, foc ? 2.0f : 1.0f);
    return sy;
  };

  // 0..2 HUD Modes (3-col grid)
  {
    RectF r0 = GetSettingsItemBounds(0);
    drawSecHeader(r0.y - 6.f, st.settings.hudMode == HudVisibilityMode::Hidden ? UiIcon::EyeOff : UiIcon::Eye,
                  "Hiển thị thanh điều khiển");
    static const char* kHudT[3] = {"Luôn hiện", "Tự động ẩn", "Luôn ẩn"};
    static const char* kHudD[3] = {"Giữ toàn bộ", "Ẩn sau 3.5s", "Trưng bày"};
    for (int i = 0; i < 3; ++i) {
      RectF b = GetSettingsItemBounds(i);
      float sy = drawCardBox(i, b, static_cast<int>(st.settings.hudMode) == i);
      ui.DrawTextEx(kHudT[i], b.x + b.w * 0.5f, sy + 23.f, 12, white, white, false, TextAlign::Center, FontFamily::Bold);
      ui.DrawTextEx(kHudD[i], b.x + b.w * 0.5f, sy + 41.f, 10, {0.78f, 0.83f, 1.0f, 0.72f},
                    {0.78f, 0.83f, 1.0f, 0.72f}, false, TextAlign::Center, FontFamily::Regular);
    }
  }

  // 3..12 Clock Styles (2-col grid)
  {
    RectF r0 = GetSettingsItemBounds(3);
    drawSecHeader(r0.y - 6.f, UiIcon::Clock, "Kiểu hiển thị đồng hồ (10 kiểu)");
    for (int i = 0; i < static_cast<int>(ClockStyle::Count); ++i) {
      int idx = 3 + i;
      RectF b = GetSettingsItemBounds(idx);
      float sy = drawCardBox(idx, b, static_cast<int>(st.settings.clockStyle) == i);
      ui.DrawTextEx(GetClockStyleMeta(static_cast<ClockStyle>(i)).label, b.x + 12.f, sy + 24.f, 12,
                    white, white, false, TextAlign::Left, FontFamily::Bold);
    }
  }

  // 13..26 Backdrops (2-col grid) + 27 Auto Backdrop
  {
    RectF r0 = GetSettingsItemBounds(13);
    drawSecHeader(r0.y - 6.f, UiIcon::Layers, "Phông nền & Đồ họa động (14 kiểu)");
    for (int i = 0; i < static_cast<int>(BackdropStyle::Count); ++i) {
      int idx = 13 + i;
      RectF b = GetSettingsItemBounds(idx);
      bool act = (!st.settings.autoBackdrop && static_cast<int>(st.settings.backdropStyle) == i);
      float sy = drawCardBox(idx, b, act);
      const auto& meta = GetBackdropMeta(static_cast<BackdropStyle>(i));
      ui.DrawTextEx(meta.label, b.x + 11.f, sy + 20.f, 12, white, white, false, TextAlign::Left, FontFamily::Bold);
      std::string sub = meta.desc;
      if (sub.size() > 28) sub = sub.substr(0, 26) + "..";
      ui.DrawTextEx(sub, b.x + 11.f, sy + 37.f, 10, {0.78f, 0.83f, 1.0f, 0.70f},
                    {0.78f, 0.83f, 1.0f, 0.70f}, false, TextAlign::Left, FontFamily::Regular);
    }
    RectF ba = GetSettingsItemBounds(27);
    float sy = drawCardBox(27, ba, st.settings.autoBackdrop);
    ui.DrawIcon(UiIcon::RefreshCw, ba.x + 18.f, sy + 20.f, 14.f, Rgba(theme.primary, 0.98f));
    ui.DrawTextEx("Tự động chuyển phông nền (30s)", ba.x + 34.f, sy + 25.f, 12, white, white, false, TextAlign::Left, FontFamily::Bold);
    ui.DrawTextEx("Chuyển mượt", ba.x + ba.w - 12.f, sy + 25.f, 10, {0.78f, 0.83f, 1.0f, 0.72f},
                  {0.78f, 0.83f, 1.0f, 0.72f}, false, TextAlign::Right, FontFamily::Regular);
  }

  // 28..45 Palettes (2-col grid w/ 2 color swatch dots) + 46 Auto Palette
  {
    RectF r0 = GetSettingsItemBounds(28);
    drawSecHeader(r0.y - 6.f, UiIcon::Palette, "Phong cách màu sắc (18 tông màu)");
    for (int i = 0; i < static_cast<int>(NeonPalette::Count); ++i) {
      int idx = 28 + i;
      RectF b = GetSettingsItemBounds(idx);
      bool act = (!st.settings.autoPalette && static_cast<int>(st.settings.palette) == i);
      float sy = drawCardBox(idx, b, act);
      const auto& pal = GetPaletteTheme(static_cast<NeonPalette>(i));
      ui.DrawTextEx(pal.name, b.x + 11.f, sy + 24.f, 12, white, white, false, TextAlign::Left, FontFamily::Bold);
      ui.DrawCircle(b.x + b.w - 26.f, sy + 19.f, 5.f, Rgba(pal.primary, 1.f), {0, 0, 0, 0}, 0.f);
      ui.DrawCircle(b.x + b.w - 14.f, sy + 19.f, 5.f, Rgba(pal.accent, 1.f), {0, 0, 0, 0}, 0.f);
    }
    RectF ba = GetSettingsItemBounds(46);
    float sy = drawCardBox(46, ba, st.settings.autoPalette);
    ui.DrawIcon(UiIcon::RefreshCw, ba.x + 18.f, sy + 20.f, 14.f, Rgba(theme.primary, 0.98f));
    ui.DrawTextEx("Tự động chuyển màu sắc (10s)", ba.x + 34.f, sy + 25.f, 12, white, white, false, TextAlign::Left, FontFamily::Bold);
    ui.DrawCircle(ba.x + ba.w - 36.f, sy + 20.f, 4.f, {0.96f, 0.45f, 0.71f, 1.f}, {0, 0, 0, 0}, 0.f);
    ui.DrawCircle(ba.x + ba.w - 25.f, sy + 20.f, 4.f, {0.22f, 0.74f, 0.97f, 1.f}, {0, 0, 0, 0}, 0.f);
    ui.DrawCircle(ba.x + ba.w - 14.f, sy + 20.f, 4.f, {0.20f, 0.83f, 0.60f, 1.f}, {0, 0, 0, 0}, 0.f);
  }

  // 47..52 Toggle Rows w/ Icons + Subtitles + Sliding Pill Switch
  struct ToggleDef {
    UiIcon ic; ColorRGBA icCol; const char* lbl; const char* desc; bool val;
  } toggles[6] = {
      {UiIcon::Clock, Rgba(theme.accent, 0.98f), "Định dạng 24 giờ", "Tắt để hiển thị AM / PM (12 giờ)", st.settings.is24Hour},
      {UiIcon::Sparkles, Rgba(theme.primary, 0.98f), "Hiển thị giây", "Kim giây quét mượt hoặc số giây", st.settings.showSeconds},
      {UiIcon::BatteryCharging, {0.42f, 0.94f, 0.72f, 1.f}, "Tiết kiệm pin tối ưu (Eco)", "Giảm hào quang neon & hạ tốc độ 30 FPS", st.settings.ecoMode},
      {UiIcon::Info, {0.65f, 0.72f, 1.0f, 0.95f}, "Vân quét CRT hoài cổ", "Lớp phủ màn hình retro thập niên 80", st.settings.scanlines},
      {UiIcon::Volume2, Rgba(theme.accent, 0.98f), "Âm thanh phím & Nhạc nền", "Tiếng phím bấm và nhạc nền từng phông nền", st.settings.buttonSound},
      {UiIcon::Gamepad2, Rgba(theme.primary, 0.98f), "Đảo nút tay cầm kiểu Xbox", "Mặc định chuẩn X55 (A phải, B dưới)", st.settings.xboxLayout},
  };
  for (int i = 0; i < 6; ++i) {
    int idx = 47 + i;
    RectF b = GetSettingsItemBounds(idx);
    float sy = drawCardBox(idx, b, false);
    ui.DrawIcon(toggles[i].ic, b.x + 20.f, sy + 20.f, 16.f, toggles[i].icCol);
    ui.DrawTextEx(toggles[i].lbl, b.x + 38.f, sy + 23.f, 13, white, white, false, TextAlign::Left, FontFamily::Bold);
    ui.DrawTextEx(toggles[i].desc, b.x + 38.f, sy + 41.f, 11, {0.78f, 0.83f, 1.0f, 0.74f},
                  {0.78f, 0.83f, 1.0f, 0.74f}, false, TextAlign::Left, FontFamily::Regular);
    DrawPillSwitch(ui, b.x + b.w - 56.f, sy + 15.f, 44.f, 24.f, toggles[i].val, theme);
  }

  // 53 & 54 Footer Guide + About Cards
  {
    RectF b53 = GetSettingsItemBounds(53);
    ui.DrawLine(b53.x, b53.y - 8.f - scrollY, b53.x + b53.w, b53.y - 8.f - scrollY, 1.0f, {0.51f, 0.55f, 0.97f, 0.20f});
    float sy53 = drawCardBox(53, b53, false);
    ui.DrawIcon(UiIcon::HelpCircle, b53.x + 20.f, sy53 + 26.f, 17.f, Rgba(theme.primary, 0.98f));
    ui.DrawTextEx("Hướng dẫn nút bấm X55", b53.x + 38.f, sy53 + 22.f, 13, white, white, false, TextAlign::Left, FontFamily::Bold);
    ui.DrawTextEx("Xem chức năng D-Pad, XYAB, L1/L2, R1/R2, START", b53.x + 38.f, sy53 + 40.f, 10,
                  {0.78f, 0.83f, 1.0f, 0.74f}, {0.78f, 0.83f, 1.0f, 0.74f}, false, TextAlign::Left, FontFamily::Regular);
    ui.DrawTextEx("Chi tiết", b53.x + b53.w - 12.f, sy53 + 30.f, 11, {0.82f, 0.86f, 1.0f, 0.72f},
                  {0.82f, 0.86f, 1.0f, 0.72f}, false, TextAlign::Right, FontFamily::Regular);

    RectF b54 = GetSettingsItemBounds(54);
    float sy54 = drawCardBox(54, b54, false);
    ui.DrawIcon(UiIcon::Info, b54.x + 20.f, sy54 + 26.f, 17.f, Rgba(theme.primary, 0.98f));
    ui.DrawTextEx("Giới thiệu (About)", b54.x + 38.f, sy54 + 22.f, 13, white, white, false, TextAlign::Left, FontFamily::Bold);
    ui.DrawTextEx("Thông tin NEON85 · Đồng hồ & Tiện ích Powkiddy X55", b54.x + 38.f, sy54 + 40.f, 10,
                  {0.78f, 0.83f, 1.0f, 0.74f}, {0.78f, 0.83f, 1.0f, 0.74f}, false, TextAlign::Left, FontFamily::Regular);
    ui.DrawTextEx("Chi tiết", b54.x + b54.w - 12.f, sy54 + 30.f, 11, {0.82f, 0.86f, 1.0f, 0.72f},
                  {0.82f, 0.86f, 1.0f, 0.72f}, false, TextAlign::Right, FontFamily::Regular);
  }

  ui.ClearClip();
}

// =========================================================================
// Guide & About Tabbed Modal (X55GuideModal.tsx Parity)
// =========================================================================
void RenderGuideModal(UiRenderer& ui, const AppRuntimeState& st, const PaletteTheme& theme) {
  if (!st.guideOpen) return;
  ColorRGBA white{1.f, 1.f, 1.f, 1.f};

  ui.DrawRoundedRect(0.f, 0.f, 1280.f, 720.f, 0.f, {0.01f, 0.02f, 0.08f, 0.44f}, {0, 0, 0, 0}, 0.f);
  ui.DrawRoundedRect(230.f, 58.f, 820.f, 604.f, 22.f,
                     {0.03f, 0.07f, 0.24f, 0.56f}, Rgba(theme.primary, 0.62f), 1.5f, true, true);

  // Header badge + Title
  ui.DrawRoundedRect(258.f, 78.f, 38.f, 38.f, 11.f, Rgba(theme.primary, 0.22f), Rgba(theme.primary, 0.65f), 1.1f);
  ui.DrawIcon(st.guideTab == 0 ? UiIcon::Gamepad2 : UiIcon::Info, 277.f, 97.f, 19.f, Rgba(theme.primary, 0.98f));

  ui.DrawTextEx(st.guideTab == 0 ? "Hướng dẫn điều khiển Powkiddy X55" : "Giới thiệu NEON85 · X55 Desk Clock",
                308.f, 96.f, 18, white, white, false, TextAlign::Left, FontFamily::Bold);
  ui.DrawTextEx(st.guideTab == 0 ? "Toàn bộ màn hình & menu đều hỗ trợ D-Pad, A/B/X/Y, L1/L2, R1/R2, SELECT & START"
                                 : "Ứng dụng đồng hồ & tiện ích tối ưu cho màn hình 1280×720 của Powkiddy X55",
                308.f, 114.f, 11, {0.78f, 0.83f, 1.0f, 0.76f}, {0.78f, 0.83f, 1.0f, 0.76f},
                false, TextAlign::Left, FontFamily::Regular);
  ui.DrawIcon(UiIcon::X, 1018.f, 97.f, 18.f, {0.78f, 0.83f, 1.0f, 0.85f});

  // Tab pill bar
  ui.DrawRoundedRect(258.f, 128.f, 276.f, 36.f, 10.f, {0.03f, 0.06f, 0.21f, 0.52f}, {0.65f, 0.72f, 1.0f, 0.20f}, 1.0f);
  auto drawTab = [&](float tx, UiIcon ic, const char* lbl, bool act) {
    if (act) {
      ui.DrawRoundedRectGradient(tx + 3.f, 131.f, 132.f, 30.f, 8.f,
                                 Rgba(theme.primary, 0.36f), Rgba(theme.secondary, 0.28f), false,
                                 Rgba(theme.primary, 0.82f), 1.2f);
    }
    ColorRGBA tc = act ? white : ColorRGBA{0.80f, 0.85f, 1.0f, 0.75f};
    ui.DrawIcon(ic, tx + 22.f, 146.f, 14.f, tc);
    ui.DrawTextEx(lbl, tx + 34.f, 150.f, 12, tc, tc, false, TextAlign::Left, FontFamily::Bold);
  };
  drawTab(258.f, UiIcon::Gamepad2, "Hướng dẫn phím", st.guideTab == 0);
  drawTab(396.f, UiIcon::Info, "About", st.guideTab == 1);
  ui.DrawTextEx("D-Pad ← / → để chuyển tab", 1024.f, 150.f, 12,
                {0.80f, 0.85f, 1.0f, 0.72f}, {0.80f, 0.85f, 1.0f, 0.72f}, false, TextAlign::Right, FontFamily::Regular);

  ui.DrawLine(258.f, 174.f, 1024.f, 174.f, 1.0f, {0.51f, 0.55f, 0.97f, 0.20f});

  ui.SetClip(250.f, 180.f, 780.f, 424.f);
  float y = 188.f - static_cast<float>(st.guideScrollY);
  if (st.guideTab == 0) {
    static const char* kGuideRows[14][2] = {
        {"L1 / R1", "Chuyển qua lại 6 chế độ (Đồng hồ, Lịch, Bấm giờ, Đếm lùi, Báo thức, Quốc tế)"},
        {"L2 / R2", "Đổi nhanh Phông nền (L2) và Tông màu neon (R2)"},
        {"START", "Mở / Đóng Menu Cài đặt chính"},
        {"SELECT", "Thoát ứng dụng (hiển thị hộp thoại xác nhận)"},
        {"← / → (Chính)", "Đổi giữa 10 kiểu đồng hồ"},
        {"↑ (Chính)", "Mở Thời tiết toàn màn hình trong suốt (X vị trí, Y làm mới)"},
        {"↓ (Chính)", "Mở nhanh Hướng dẫn phím & Giới thiệu (About)"},
        {"X (Chính)", "Chuyển định dạng 12H / 24H"},
        {"B (Chính)", "Chuyển 3 chế độ thanh điều khiển (Luôn hiện / Tự động / Ẩn)"},
        {"A / Y (Chính)", "A bật/tắt Nhạc nền & Âm phím · Y bật/tắt Tiết kiệm pin (Eco)"},
        {"B (Chức năng)", "Ở Lịch, Bấm giờ, Đếm lùi, Báo thức, Quốc tế: quay lại Đồng hồ"},
        {"Bấm giờ / Đếm lùi", "Chạy ngầm liên tục khi chuyển chế độ cho tới khi bấm Đặt lại"},
        {"Báo thức", "X tạo mới · ↑↓ chọn thẻ · ←→ chọn nút · A xác nhận"},
        {"Giờ quốc tế", "X mở Bản đồ thế giới · D-Pad nhảy thành phố · A thêm · Y xóa"},
    };
    for (int i = 0; i < 14; ++i) {
      ui.DrawRoundedRect(258.f, y, 764.f, 35.f, 9.f,
                         {0.04f, 0.09f, 0.30f, 0.36f}, {0.51f, 0.55f, 0.97f, 0.16f}, 1.0f);
      ui.DrawRoundedRect(266.f, y + 6.f, 144.f, 23.f, 6.f,
                         Rgba(theme.primary, 0.22f), Rgba(theme.primary, 0.55f), 0.9f);
      ui.DrawTextEx(kGuideRows[i][0], 338.f, y + 22.f, 11, white, white, false, TextAlign::Center, FontFamily::Display);
      ui.DrawTextEx(kGuideRows[i][1], 422.f, y + 22.f, 12, {0.92f, 0.95f, 1.0f, 0.92f},
                    {0.92f, 0.95f, 1.0f, 0.92f}, false, TextAlign::Left, FontFamily::Regular);
      y += 41.f;
    }
  } else {
    ui.DrawRoundedRect(258.f, y, 764.f, 92.f, 12.f,
                       {0.04f, 0.09f, 0.30f, 0.36f}, {0.51f, 0.55f, 0.97f, 0.20f}, 1.0f);
    ui.DrawIcon(UiIcon::Sparkles, 282.f, y + 24.f, 16.f, Rgba(theme.primary, 0.98f));
    ui.DrawTextEx("NEON85 — X55 Native Edition (C++17 · SDL2 · OpenGL ES 3.0)", 300.f, y + 29.f, 15,
                  white, white, false, TextAlign::Left, FontFamily::Bold);
    ui.DrawTextEx("Thiết kế chuyên biệt cho Powkiddy X55 (RK3566 / Mali-G52 / ROCKNIX 1280×720).", 276.f, y + 54.f, 13,
                  {0.90f, 0.94f, 1.0f, 0.88f}, {0.90f, 0.94f, 1.0f, 0.88f}, false, TextAlign::Left, FontFamily::Regular);
    ui.DrawTextEx("Hỗ trợ đầy đủ nút bấm vật lý, cần analog, bàn phím và cảm ứng.", 276.f, y + 74.f, 12,
                  {0.80f, 0.85f, 1.0f, 0.76f}, {0.80f, 0.85f, 1.0f, 0.76f}, false, TextAlign::Left, FontFamily::Regular);
    y += 106.f;

    // 2 feature cards
    ui.DrawRoundedRect(258.f, y, 374.f, 122.f, 12.f,
                       {0.04f, 0.09f, 0.30f, 0.34f}, {0.51f, 0.55f, 0.97f, 0.18f}, 1.0f);
    ui.DrawTextEx("Hiển thị & Đồ họa", 276.f, y + 24.f, 13, Rgba(theme.primary, 0.98f),
                  Rgba(theme.primary, 0.98f), false, TextAlign::Left, FontFamily::Bold);
    ui.DrawTextEx("· 10 kiểu mặt đồng hồ + phản chiếu sàn 3D", 276.f, y + 48.f, 12, {0.9f, 0.94f, 1.0f, 0.86f}, {0.9f, 0.94f, 1.0f, 0.86f}, false, TextAlign::Left, FontFamily::Regular);
    ui.DrawTextEx("· 14 phông nền shader GLES3 60 FPS", 276.f, y + 68.f, 12, {0.9f, 0.94f, 1.0f, 0.86f}, {0.9f, 0.94f, 1.0f, 0.86f}, false, TextAlign::Left, FontFamily::Regular);
    ui.DrawTextEx("· 18 bảng màu chuyển mượt & Tiết kiệm pin", 276.f, y + 88.f, 12, {0.9f, 0.94f, 1.0f, 0.86f}, {0.9f, 0.94f, 1.0f, 0.86f}, false, TextAlign::Left, FontFamily::Regular);

    ui.DrawRoundedRect(648.f, y, 374.f, 122.f, 12.f,
                       {0.04f, 0.09f, 0.30f, 0.34f}, {0.51f, 0.55f, 0.97f, 0.18f}, 1.0f);
    ui.DrawTextEx("Tiện ích tích hợp", 666.f, y + 24.f, 13, Rgba(theme.accent, 0.98f),
                  Rgba(theme.accent, 0.98f), false, TextAlign::Left, FontFamily::Bold);
    ui.DrawTextEx("· Lịch Vạn Niên Âm · Dương Việt Nam & Can Chi", 666.f, y + 48.f, 12, {0.9f, 0.94f, 1.0f, 0.86f}, {0.9f, 0.94f, 1.0f, 0.86f}, false, TextAlign::Left, FontFamily::Regular);
    ui.DrawTextEx("· Thời tiết Open-Meteo dự báo 5 ngày", 666.f, y + 68.f, 12, {0.9f, 0.94f, 1.0f, 0.86f}, {0.9f, 0.94f, 1.0f, 0.86f}, false, TextAlign::Left, FontFamily::Regular);
    ui.DrawTextEx("· Bấm giờ, Đếm lùi, Báo thức & Bản đồ Thế giới", 666.f, y + 88.f, 12, {0.9f, 0.94f, 1.0f, 0.86f}, {0.9f, 0.94f, 1.0f, 0.86f}, false, TextAlign::Left, FontFamily::Regular);
    y += 136.f;

    ui.DrawRoundedRect(258.f, y, 764.f, 118.f, 12.f,
                       {0.04f, 0.09f, 0.30f, 0.34f}, {0.51f, 0.55f, 0.97f, 0.18f}, 1.0f);
    ui.DrawIcon(UiIcon::Music2, 282.f, y + 24.f, 15.f, Rgba(theme.secondary, 0.98f));
    ui.DrawTextEx("Tự thay nhạc nền & chuông báo thức (.mp3 / .ogg / .wav / .flac)", 300.f, y + 28.f, 13,
                  white, white, false, TextAlign::Left, FontFamily::Bold);
    ui.DrawTextEx("Nhạc nền (audio/music/*.mp3): grid, warp, wave, rain, aurora, fluid, ribbon, bubbles, matrix, highway, tunnel, fireflies, prism, void",
                  276.f, y + 54.f, 11, {0.86f, 0.90f, 1.0f, 0.84f}, {0.86f, 0.90f, 1.0f, 0.84f}, false, TextAlign::Left, FontFamily::Regular);
    ui.DrawTextEx("Chuông (audio/alarms/*.mp3): outrun, laser, midnight, crystal, quartz (tự dùng Synth nếu không có file rời)",
                  276.f, y + 76.f, 11, {0.86f, 0.90f, 1.0f, 0.84f}, {0.86f, 0.90f, 1.0f, 0.84f}, false, TextAlign::Left, FontFamily::Regular);
  }
  ui.ClearClip();

  ui.DrawLine(258.f, 608.f, 1024.f, 608.f, 1.0f, {0.51f, 0.55f, 0.97f, 0.20f});
  ui.DrawTextEx("← / → đổi tab · ↑ / ↓ cuộn nội dung · A / B / START để đóng", 258.f, 638.f, 12,
                {0.80f, 0.84f, 1.0f, 0.78f}, {0.80f, 0.84f, 1.0f, 0.78f}, false, TextAlign::Left, FontFamily::Regular);
  if (!st.settings.ecoMode) {
    ui.DrawRoundedRectGlow(928.f, 616.f, 96.f, 34.f, 10.f, Rgba(theme.primary, 0.28f), 9.f, true);
  }
  ui.DrawRoundedRectGradient(928.f, 616.f, 96.f, 34.f, 10.f,
                             Rgba(theme.primary, 0.38f), Rgba(theme.secondary, 0.30f), false,
                             Rgba(theme.primary, 0.85f), 1.2f);
  ui.DrawTextEx("Đóng (B)", 976.f, 638.f, 13, white, white, false, TextAlign::Center, FontFamily::Bold);
}

// =========================================================================
// Global Overlays: Toast, Exit Confirm, Ringing Alarm, Timer Finished
// =========================================================================
void RenderOverlays(UiRenderer& ui, const AppRuntimeState& st, const PaletteTheme& theme) {
  ColorRGBA white{1.f, 1.f, 1.f, 1.f};

  if (st.hudToastTimer > 0.0f && !st.hudToastText.empty()) {
    float tw = ui.MeasureText(st.hudToastText, 13, FontFamily::Bold) + 38.f;
    ui.DrawRoundedRect(640.f - tw * 0.5f, 76.f, tw, 34.f, 11.f,
                       {0.04f, 0.08f, 0.27f, 0.42f}, Rgba(theme.primary, 0.50f), 1.2f, true, true);
    ui.DrawTextEx(st.hudToastText, 640.f, 98.f, 13, white, white, false, TextAlign::Center, FontFamily::Bold);
  }

  if (st.exitConfirmOpen) {
    ui.DrawRoundedRect(0.f, 0.f, 1280.f, 720.f, 0.f, {0.01f, 0.02f, 0.08f, 0.42f}, {0, 0, 0, 0}, 0.f);
    ui.DrawRoundedRect(435.f, 232.f, 410.f, 256.f, 22.f,
                       {0.03f, 0.07f, 0.24f, 0.58f}, Rgba(theme.primary, 0.60f), 1.5f, true, true);
    ui.DrawRoundedRect(615.f, 256.f, 50.f, 50.f, 25.f, Rgba(theme.primary, 0.22f), Rgba(theme.primary, 0.65f), 1.1f);
    ui.DrawIcon(UiIcon::Info, 640.f, 281.f, 24.f, Rgba(theme.primary, 0.98f));

    ui.DrawTextEx("Thoát ứng dụng?", 640.f, 336.f, 22, white, white, false, TextAlign::Center, FontFamily::Bold);
    ui.DrawTextEx("Bạn có chắc chắn muốn đóng NEON85 Clock không?", 640.f, 364.f, 13,
                  {0.85f, 0.90f, 1.0f, 0.85f}, {0.85f, 0.90f, 1.0f, 0.85f}, false, TextAlign::Center, FontFamily::Regular);

    ui.DrawRoundedRect(468.f, 404.f, 162.f, 44.f, 12.f, {0.04f, 0.09f, 0.30f, 0.40f},
                       (st.exitBtnFocus == 0) ? ColorRGBA{1, 1, 1, 0.95f} : ColorRGBA{0.65f, 0.72f, 1.0f, 0.25f},
                       (st.exitBtnFocus == 0) ? 2.f : 1.1f);
    ui.DrawTextEx("Ở lại  [B]", 549.f, 431.f, 14, white, white, false, TextAlign::Center, FontFamily::Bold);

    if (!st.settings.ecoMode) {
      ui.DrawRoundedRectGlow(650.f, 404.f, 162.f, 44.f, 12.f, Rgba(theme.primary, 0.30f), 10.f, true);
    }
    ui.DrawRoundedRectGradient(650.f, 404.f, 162.f, 44.f, 12.f,
                               Rgba(theme.primary, 0.42f), Rgba(theme.secondary, 0.34f), false,
                               (st.exitBtnFocus == 1) ? ColorRGBA{1, 1, 1, 0.95f} : Rgba(theme.primary, 0.85f),
                               (st.exitBtnFocus == 1) ? 2.f : 1.2f, false, true);
    ui.DrawTextEx("Thoát  [A]", 731.f, 431.f, 14, white, white, false, TextAlign::Center, FontFamily::Bold);
  }

  if (!st.ringingAlarmId.empty()) {
    ui.DrawRoundedRect(0.f, 0.f, 1280.f, 720.f, 0.f, {0.01f, 0.02f, 0.08f, 0.46f}, {0, 0, 0, 0}, 0.f);
    if (!st.settings.ecoMode) {
      ui.DrawRoundedRectGlow(415.f, 198.f, 450.f, 324.f, 24.f, Rgba(theme.primary, 0.32f), 18.f, true);
    }
    ui.DrawRoundedRect(415.f, 198.f, 450.f, 324.f, 24.f,
                       {0.03f, 0.07f, 0.24f, 0.58f}, Rgba(theme.primary, 0.75f), 2.0f, true, true);

    ui.DrawRoundedRect(608.f, 224.f, 64.f, 64.f, 32.f, Rgba(theme.primary, 0.22f), Rgba(theme.primary, 0.75f), 1.3f);
    ui.DrawIcon(UiIcon::BellRing, 640.f, 256.f, 30.f, Rgba(theme.primary, 0.98f));

    ColorRGBA glow = Rgba(theme.primary, 0.72f);
    ui.DrawTextEx(st.ringingAlarmTime, 640.f, 344.f, 50, white, white, false, TextAlign::Center, FontFamily::Display, &glow, 12.f);
    ui.DrawTextEx(st.ringingAlarmLabel, 640.f, 382.f, 19, Rgba(theme.secondary, 0.98f),
                  Rgba(theme.secondary, 0.98f), false, TextAlign::Center, FontFamily::Bold);

    ui.DrawRoundedRect(446.f, 434.f, 184.f, 44.f, 12.f, {0.04f, 0.09f, 0.30f, 0.44f}, {0.65f, 0.72f, 1.0f, 0.30f}, 1.1f);
    ui.DrawTextEx("Báo lại 5 phút  [B]", 538.f, 461.f, 13, white, white, false, TextAlign::Center, FontFamily::Bold);

    if (!st.settings.ecoMode) {
      ui.DrawRoundedRectGlow(650.f, 434.f, 184.f, 44.f, 12.f, Rgba(theme.primary, 0.30f), 10.f, true);
    }
    ui.DrawRoundedRectGradient(650.f, 434.f, 184.f, 44.f, 12.f,
                               Rgba(theme.primary, 0.42f), Rgba(theme.secondary, 0.34f), false,
                               Rgba(theme.primary, 0.90f), 1.4f, false, true);
    ui.DrawTextEx("Tắt báo thức  [A]", 742.f, 461.f, 13, white, white, false, TextAlign::Center, FontFamily::Bold);
  } else if (st.timerFinished && (st.weatherOpen || st.mode != AppMode::Timer)) {
    ui.DrawRoundedRect(0.f, 0.f, 1280.f, 720.f, 0.f, {0.01f, 0.02f, 0.08f, 0.40f}, {0, 0, 0, 0}, 0.f);
    if (!st.settings.ecoMode) {
      ui.DrawRoundedRectGlow(440.f, 232.f, 400.f, 256.f, 22.f, Rgba(theme.primary, 0.24f), 14.f, true);
    }
    ui.DrawRoundedRect(440.f, 232.f, 400.f, 256.f, 22.f,
                       {0.03f, 0.07f, 0.24f, 0.58f}, Rgba(theme.primary, 0.65f), 1.6f, true, true);
    ui.DrawRoundedRect(610.f, 258.f, 60.f, 60.f, 30.f, Rgba(theme.primary, 0.22f), Rgba(theme.primary, 0.72f), 1.2f);
    ui.DrawIcon(UiIcon::BellRing, 640.f, 288.f, 28.f, Rgba(theme.primary, 0.98f));

    ui.DrawTextEx("Hết giờ đếm ngược!", 640.f, 356.f, 22, white, white, false, TextAlign::Center, FontFamily::Bold);
    if (!st.settings.ecoMode) {
      ui.DrawRoundedRectGlow(505.f, 404.f, 270.f, 44.f, 12.f, Rgba(theme.primary, 0.30f), 10.f, true);
    }
    ui.DrawRoundedRectGradient(505.f, 404.f, 270.f, 44.f, 12.f,
                               Rgba(theme.primary, 0.42f), Rgba(theme.secondary, 0.34f), false,
                               Rgba(theme.primary, 0.88f), 1.4f, false, true);
    ui.DrawTextEx("Tắt chuông  [A / B]", 640.f, 431.f, 15, white, white, false, TextAlign::Center, FontFamily::Bold);
  }
}

} // namespace neon85
