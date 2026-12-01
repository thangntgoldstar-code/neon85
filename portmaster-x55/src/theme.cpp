#include "theme.hpp"

#include <algorithm>
#include <cmath>
#include <dirent.h>
#include <fstream>
#include <sstream>

namespace neon85 {

namespace {

constexpr ColorRGB Hex(uint32_t rgb) {
  return ColorRGB{
      static_cast<float>((rgb >> 16) & 0xFF) / 255.0f,
      static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
      static_cast<float>(rgb & 0xFF) / 255.0f,
  };
}

ColorRGB LerpColor(const ColorRGB& a, const ColorRGB& b, float t) {
  return ColorRGB{
      a.r + (b.r - a.r) * t,
      a.g + (b.g - a.g) * t,
      a.b + (b.b - a.b) * t,
  };
}

float SmoothStep01(float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

const PaletteTheme kPalettes[static_cast<int>(NeonPalette::Count)] = {
    {NeonPalette::Outrun, "outrun", "Neon Tím Hồng", Hex(0xf472b6), Hex(0xc084fc), Hex(0x38bdf8), Hex(0x03071c), Hex(0x070f36), Hex(0x2a0f4a)},
    {NeonPalette::Cyberblue, "cyberblue", "Xanh Lam Điện Tử", Hex(0x38bdf8), Hex(0xe879f9), Hex(0x818cf8), Hex(0x020617), Hex(0x071338), Hex(0x161b54)},
    {NeonPalette::Sunset, "sunset", "Hoàng Hôn 1985", Hex(0xfb7185), Hex(0xf0abfc), Hex(0xfbbf24), Hex(0x04081d), Hex(0x0c123d), Hex(0x3b0e42)},
    {NeonPalette::Emerald, "emerald", "Lục Bảo Cyber", Hex(0x34d399), Hex(0x22d3ee), Hex(0xa78bfa), Hex(0x020817), Hex(0x061830), Hex(0x0a2e3d)},
    {NeonPalette::Ultraviolet, "ultraviolet", "Tím Cực Quang", Hex(0xa855f7), Hex(0xf0abfc), Hex(0x60a5fa), Hex(0x03061a), Hex(0x0b0e3b), Hex(0x2b0d59)},
    {NeonPalette::Crimson, "crimson", "Hồng Ngọc Arcade", Hex(0xfb7185), Hex(0x60a5fa), Hex(0x38bdf8), Hex(0x030719), Hex(0x0a1033), Hex(0x3b0b2d)},
    {NeonPalette::Amber, "amber", "Vàng Hổ Phách", Hex(0xfbbf24), Hex(0xf97316), Hex(0xfde047), Hex(0x050817), Hex(0x121536), Hex(0x3a1b19)},
    {NeonPalette::Ice, "ice", "Băng Giá Bắc Cực", Hex(0x67e8f9), Hex(0x93c5fd), Hex(0xe0f2fe), Hex(0x02091c), Hex(0x071b3d), Hex(0x10345c)},
    {NeonPalette::Sakura, "sakura", "Anh Đào Đêm", Hex(0xf9a8d4), Hex(0xfb7185), Hex(0xfde68a), Hex(0x05071b), Hex(0x13113b), Hex(0x3d1545)},
    {NeonPalette::Cobalt, "cobalt", "Cobalt Biển Sâu", Hex(0x60a5fa), Hex(0x34d399), Hex(0xa5b4fc), Hex(0x02071a), Hex(0x06153c), Hex(0x0e295e)},
    {NeonPalette::Gold, "gold", "Hoàng Kim Neon", Hex(0xfacc15), Hex(0xfb7185), Hex(0x38bdf8), Hex(0x04071a), Hex(0x0e133b), Hex(0x351c3d)},
    {NeonPalette::Mint, "mint", "Bạc Hà Tĩnh Lặng", Hex(0x2dd4bf), Hex(0x818cf8), Hex(0x67e8f9), Hex(0x02081a), Hex(0x061736), Hex(0x0b2f45)},
    {NeonPalette::Prism, "prism", "Lăng Kính Rực Rỡ", Hex(0xff7a2f), Hex(0xec4899), Hex(0x3b82f6), Hex(0x160c3b), Hex(0x431561), Hex(0xb53726)},
    {NeonPalette::Spectrum, "spectrum", "Lam Ngọc Đa Sắc", Hex(0x38bdf8), Hex(0xa855f7), Hex(0xfb7185), Hex(0x06143b), Hex(0x132a6e), Hex(0x311b6e)},
    {NeonPalette::Coralwave, "coralwave", "Cam Đào Rực Sáng", Hex(0xfb923c), Hex(0xf43f5e), Hex(0xfde047), Hex(0x1f0b2e), Hex(0x521438), Hex(0x9c3621)},
    {NeonPalette::Tropical, "tropical", "Nhiệt Đới Tươi Sáng", Hex(0x22d3ee), Hex(0x34d399), Hex(0x6366f1), Hex(0x051f33), Hex(0x0b3854), Hex(0x1d4ed8)},
    {NeonPalette::AuroraBright, "auroraBright", "Cực Quang Rực Cháy", Hex(0x4ade80), Hex(0x2dd4bf), Hex(0xe879f9), Hex(0x071b30), Hex(0x0c3547), Hex(0x431a66)},
    {NeonPalette::Rubyviolet, "rubyviolet", "Ruby Lam Tím", Hex(0xfb7185), Hex(0xa855f7), Hex(0x38bdf8), Hex(0x15082e), Hex(0x2d1259), Hex(0x701a4e)},
};

const BackdropMeta kBackdrops[static_cast<int>(BackdropStyle::Count)] = {
    {BackdropStyle::Grid, "grid", "Lưới 3D Outrun", "Mặt trời 80s, núi & lưới phản quang"},
    {BackdropStyle::Warp, "warp", "Du Hành Vũ Trụ", "Các vệt sao tốc độ ánh sáng"},
    {BackdropStyle::Wave, "wave", "Sóng Âm Synthwave", "Sóng dao động điện tử phát sáng"},
    {BackdropStyle::Rain, "rain", "Mưa Neon Đêm", "Đô thị đêm & vệt sáng phản chiếu"},
    {BackdropStyle::Aurora, "aurora", "Cực Quang Neon", "Cực quang dịu êm & mặt nước gợn sóng"},
    {BackdropStyle::Fluid, "fluid", "Sắc Màu Hòa Quyện", "Mảng màu rực rỡ di chuyển & biến chuyển liên tục"},
    {BackdropStyle::Ribbon, "ribbon", "Dải Sóng Lưới", "Đường cong lượn sóng đa sắc chuyển động mượt mà"},
    {BackdropStyle::Bubbles, "bubbles", "Bong Bóng Sắc Màu", "Bong bóng to nhỏ rực rỡ trôi nhẹ hòa quyện"},
    {BackdropStyle::Matrix, "matrix", "Dòng Chảy Ma Trận", "Mưa ký tự số cyber rơi rực rỡ"},
    {BackdropStyle::Highway, "highway", "Cao Tốc Neon 80s", "Đường cao tốc, đèn đường & cây bên lộ"},
    {BackdropStyle::Tunnel, "tunnel", "Đường Hầm Hồi Ức", "Đường hầm không gian 3D phát sáng"},
    {BackdropStyle::Fireflies, "fireflies", "Đêm Đom Đóm", "Rừng đêm tĩnh lặng & đom đóm lập lòe dịu nhẹ"},
    {BackdropStyle::Prism, "prism", "Khúc Xạ Pha Lê", "Tia sáng lăng kính & tinh thể nổi lấp lánh"},
    {BackdropStyle::Void, "void", "Xanh Thẳm Tĩnh Lặng", "Ánh sáng chuyển động cực nhẹ, tiết kiệm pin"},
};

const ClockStyleMeta kClockStyles[static_cast<int>(ClockStyle::Count)] = {
    {ClockStyle::Digital, "Số Neon 80s", "Số Neon"},
    {ClockStyle::Segment, "Thanh Tinh Thể LCD", "Thanh LCD"},
    {ClockStyle::Flip, "Lịch Lật Cơ Khí", "Lật Lịch"},
    {ClockStyle::Analog, "Đồng Hồ Kim Retro", "Kim Retro"},
    {ClockStyle::Matrix, "LED Ma Trận Arcade", "Ma Trận"},
    {ClockStyle::Radar, "Vòng Quỹ Đạo Cyber", "Quỹ Đạo"},
    {ClockStyle::GlassDual, "Kính Mờ Song Hành", "Kính Đôi"},
    {ClockStyle::GlassCrystal, "Thủy Tinh Trong Suốt", "Thủy Tinh"},
    {ClockStyle::FallingBars, "Thanh Sáng Rơi", "Thanh Rơi"},
    {ClockStyle::Minimal, "Tối Giản Khổng Lồ", "Tối Giản"},
};

const AlarmSoundMeta kAlarmSounds[static_cast<int>(AlarmSoundId::Count)] = {
    {AlarmSoundId::Outrun, "outrun", "Outrun Arpeggio", "Hợp âm synth sóng đôi thập niên 80 ấm áp"},
    {AlarmSoundId::Laser, "laser", "Arcade Pulse", "Nhịp điện tử cổ điển rộn ràng"},
    {AlarmSoundId::Midnight, "midnight", "Midnight Pad", "Âm thanh trầm lắng ngân vang dịu nhẹ"},
    {AlarmSoundId::Crystal, "crystal", "Crystal DX Bell", "Tiếng chuông FM trong trẻo sắc nét"},
    {AlarmSoundId::Quartz, "quartz", "Quartz Retro Beep", "Tiếng bíp đồng hồ điện tử hoài cổ"},
};

} // namespace

const PaletteTheme& GetPaletteTheme(NeonPalette p) {
  int idx = std::clamp(static_cast<int>(p), 0, static_cast<int>(NeonPalette::Count) - 1);
  return kPalettes[idx];
}

const BackdropMeta& GetBackdropMeta(BackdropStyle b) {
  int idx = std::clamp(static_cast<int>(b), 0, static_cast<int>(BackdropStyle::Count) - 1);
  return kBackdrops[idx];
}

const ClockStyleMeta& GetClockStyleMeta(ClockStyle c) {
  int idx = std::clamp(static_cast<int>(c), 0, static_cast<int>(ClockStyle::Count) - 1);
  return kClockStyles[idx];
}

const AlarmSoundMeta& GetAlarmSoundMeta(AlarmSoundId s) {
  int idx = std::clamp(static_cast<int>(s), 0, static_cast<int>(AlarmSoundId::Count) - 1);
  return kAlarmSounds[idx];
}

void SmoothPaletteState::SetTarget(NeonPalette p, float durationSec) {
  const PaletteTheme& next = GetPaletteTheme(p);
  if (!initialized_) {
    initialized_ = true;
    current_ = next;
    from_ = next;
    to_ = next;
    elapsed_ = 1.0f;
    duration_ = 0.01f;
    return;
  }
  if (to_.id == next.id) return;
  from_ = current_;
  to_ = next;
  elapsed_ = 0.0f;
  duration_ = std::max(0.05f, durationSec);
}

void SmoothPaletteState::Update(float dt) {
  if (!initialized_) {
    initialized_ = true;
    return;
  }
  if (elapsed_ >= duration_) {
    current_ = to_;
    return;
  }
  elapsed_ = std::min(duration_, elapsed_ + std::max(0.0f, dt));
  float t = SmoothStep01(elapsed_ / duration_);
  current_.id = to_.id;
  current_.key = to_.key;
  current_.name = to_.name;
  current_.primary = LerpColor(from_.primary, to_.primary, t);
  current_.secondary = LerpColor(from_.secondary, to_.secondary, t);
  current_.accent = LerpColor(from_.accent, to_.accent, t);
  current_.skyTop = LerpColor(from_.skyTop, to_.skyTop, t);
  current_.skyMid = LerpColor(from_.skyMid, to_.skyMid, t);
  current_.skyHorizon = LerpColor(from_.skyHorizon, to_.skyHorizon, t);
}

PaletteTheme SmoothPaletteState::Current() const {
  return current_;
}

BatteryStatusInfo ReadRocknixBattery() {
  BatteryStatusInfo info;
  DIR* dir = opendir("/sys/class/power_supply");
  if (!dir) return info;

  struct dirent* ent = nullptr;
  while ((ent = readdir(dir)) != nullptr) {
    if (ent->d_name[0] == '.') continue;
    std::string base = std::string("/sys/class/power_supply/") + ent->d_name;
    std::ifstream capFile(base + "/capacity");
    if (!capFile.is_open()) continue;

    int cap = 100;
    capFile >> cap;
    info.level = std::clamp(cap, 0, 100);
    info.supported = true;

    std::ifstream statFile(base + "/status");
    if (statFile.is_open()) {
      std::string status;
      std::getline(statFile, status);
      info.charging = (status.find("Charging") != std::string::npos ||
                       status.find("Full") != std::string::npos);
    }
    break;
  }
  closedir(dir);
  return info;
}

std::vector<WorldCity> DefaultWorldCities() {
  return {
      {"Asia/Ho_Chi_Minh", "TP. Hồ Chí Minh", "Việt Nam", 420, 10.82f, 106.63f},
      {"Asia/Tokyo", "Tokyo", "Nhật Bản", 540, 35.68f, 139.69f},
      {"Europe/London", "London", "Anh", 0, 51.50f, -0.12f},
      {"America/New_York", "New York", "Hoa Kỳ", -300, 40.71f, -74.00f},
  };
}

std::vector<WorldCity> CatalogWorldCities() {
  return {
      // Châu Á
      {"Asia/Ho_Chi_Minh", "TP. Hồ Chí Minh", "Việt Nam", 420, 10.82f, 106.63f},
      {"Asia/Bangkok", "Bangkok", "Thái Lan", 420, 13.75f, 100.50f},
      {"Asia/Singapore", "Singapore", "Singapore", 480, 1.35f, 103.82f},
      {"Asia/Kuala_Lumpur", "Kuala Lumpur", "Malaysia", 480, 3.14f, 101.69f},
      {"Asia/Jakarta", "Jakarta", "Indonesia", 420, -6.21f, 106.85f},
      {"Asia/Manila", "Manila", "Philippines", 480, 14.60f, 120.98f},
      {"Asia/Hong_Kong", "Hồng Kông", "Trung Quốc", 480, 22.32f, 114.17f},
      {"Asia/Taipei", "Đài Bắc", "Đài Loan", 480, 25.03f, 121.57f},
      {"Asia/Shanghai", "Thượng Hải", "Trung Quốc", 480, 31.23f, 121.47f},
      {"Asia/Tokyo", "Tokyo", "Nhật Bản", 540, 35.68f, 139.69f},
      {"Asia/Seoul", "Seoul", "Hàn Quốc", 540, 37.56f, 126.97f},
      {"Asia/Kolkata", "Mumbai", "Ấn Độ", 330, 19.07f, 72.88f},
      {"Asia/Kathmandu", "Kathmandu", "Nepal", 345, 27.72f, 85.32f},
      {"Asia/Almaty", "Almaty", "Kazakhstan", 300, 43.24f, 76.89f},
      {"Asia/Tashkent", "Tashkent", "Uzbekistan", 300, 41.30f, 69.24f},
      {"Asia/Dubai", "Dubai", "UAE", 240, 25.20f, 55.27f},
      {"Asia/Riyadh", "Riyadh", "Ả Rập Xê Út", 180, 24.71f, 46.68f},
      {"Asia/Jerusalem", "Jerusalem", "Israel", 120, 31.77f, 35.21f},

      // Châu Âu
      {"Europe/Istanbul", "Istanbul", "Thổ Nhĩ Kỳ", 180, 41.01f, 28.98f},
      {"Europe/Athens", "Athens", "Hy Lạp", 120, 37.98f, 23.73f},
      {"Europe/Moscow", "Moscow", "Nga", 180, 55.75f, 37.62f},
      {"Europe/Stockholm", "Stockholm", "Thụy Điển", 60, 59.33f, 18.07f},
      {"Europe/Warsaw", "Warsaw", "Ba Lan", 60, 52.23f, 21.01f},
      {"Europe/Vienna", "Vienna", "Áo", 60, 48.21f, 16.37f},
      {"Europe/Rome", "Rome", "Ý", 60, 41.90f, 12.50f},
      {"Europe/Berlin", "Berlin", "Đức", 60, 52.52f, 13.40f},
      {"Europe/Zurich", "Zurich", "Thụy Sĩ", 60, 47.37f, 8.54f},
      {"Europe/Amsterdam", "Amsterdam", "Hà Lan", 60, 52.37f, 4.90f},
      {"Europe/Paris", "Paris", "Pháp", 60, 48.85f, 2.35f},
      {"Europe/Madrid", "Madrid", "Tây Ban Nha", 60, 40.42f, -3.70f},
      {"Europe/Lisbon", "Lisbon", "Bồ Đào Nha", 0, 38.72f, -9.14f},
      {"Europe/London", "London", "Anh", 0, 51.50f, -0.12f},
      {"Europe/Dublin", "Dublin", "Ireland", 0, 53.35f, -6.26f},
      {"Atlantic/Reykjavik", "Reykjavik", "Iceland", 0, 64.15f, -21.94f},

      // Châu Phi
      {"Africa/Cairo", "Cairo", "Ai Cập", 120, 30.04f, 31.24f},
      {"Africa/Addis_Ababa", "Addis Ababa", "Ethiopia", 180, 9.03f, 38.74f},
      {"Africa/Nairobi", "Nairobi", "Kenya", 180, -1.29f, 36.82f},
      {"Africa/Johannesburg", "Johannesburg", "Nam Phi", 120, -26.20f, 28.04f},
      {"Africa/Lagos", "Lagos", "Nigeria", 60, 6.52f, 3.38f},
      {"Africa/Casablanca", "Casablanca", "Ma-rốc", 60, 33.57f, -7.59f},
      {"Africa/Dakar", "Dakar", "Senegal", 0, 14.72f, -17.47f},

      // Bắc & Trung Mỹ
      {"America/New_York", "New York", "Hoa Kỳ", -300, 40.71f, -74.00f},
      {"America/Toronto", "Toronto", "Canada", -300, 43.65f, -79.38f},
      {"America/Chicago", "Chicago", "Hoa Kỳ", -360, 41.88f, -87.63f},
      {"America/Mexico_City", "Mexico City", "Mexico", -360, 19.43f, -99.13f},
      {"America/Denver", "Denver", "Hoa Kỳ", -420, 39.74f, -104.99f},
      {"America/Phoenix", "Phoenix", "Hoa Kỳ", -420, 33.45f, -112.07f},
      {"America/Los_Angeles", "Los Angeles", "Hoa Kỳ", -480, 34.05f, -118.24f},
      {"America/Vancouver", "Vancouver", "Canada", -480, 49.28f, -123.12f},
      {"America/Anchorage", "Anchorage", "Hoa Kỳ", -540, 61.22f, -149.90f},
      {"Pacific/Honolulu", "Honolulu", "Hawaii", -600, 21.30f, -157.86f},

      // Nam Mỹ
      {"America/Bogota", "Bogotá", "Colombia", -300, 4.71f, -74.07f},
      {"America/Lima", "Lima", "Peru", -300, -12.05f, -77.04f},
      {"America/Santiago", "Santiago", "Chile", -240, -33.45f, -70.67f},
      {"America/Argentina/Buenos_Aires", "Buenos Aires", "Argentina", -180, -34.60f, -58.38f},
      {"America/Sao_Paulo", "São Paulo", "Brazil", -180, -23.55f, -46.63f},

      // Châu Đại Dương & Thái Bình Dương
      {"Australia/Perth", "Perth", "Úc", 480, -31.95f, 115.86f},
      {"Australia/Sydney", "Sydney", "Úc", 600, -33.87f, 151.21f},
      {"Australia/Melbourne", "Melbourne", "Úc", 600, -37.81f, 144.96f},
      {"Pacific/Auckland", "Auckland", "New Zealand", 720, -36.85f, 174.76f},
      {"Pacific/Fiji", "Suva", "Fiji", 720, -18.14f, 178.44f},
  };
}

void LoadSettings(const std::string& path, ClockSettings& s,
                  std::vector<AlarmItem>& alarms, std::vector<WorldCity>& cities,
                  WeatherLocation& weatherLoc, int& timerTotalSec, AlarmSoundId& timerSound) {
  std::ifstream in(path);
  if (!in.is_open()) return;

  std::vector<AlarmItem> loadedAlarms;
  std::vector<WorldCity> loadedCities;
  bool hasAlarmsSection = false;
  bool hasCitiesSection = false;
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    auto eq = line.find('=');
    if (eq == std::string::npos) continue;
    std::string k = line.substr(0, eq);
    std::string v = line.substr(eq + 1);
    auto parseIntSafe = [](const std::string& str, int defVal) {
      if (str.empty()) return defVal;
      try {
        return std::stoi(str);
      } catch (...) {
        return defVal;
      }
    };
    auto toInt = [&](int defVal) { return parseIntSafe(v, defVal); };
    if (k == "clockStyle") s.clockStyle = static_cast<ClockStyle>(std::clamp(toInt(0), 0, static_cast<int>(ClockStyle::Count) - 1));
    else if (k == "backdropStyle") s.backdropStyle = static_cast<BackdropStyle>(std::clamp(toInt(0), 0, static_cast<int>(BackdropStyle::Count) - 1));
    else if (k == "autoBackdrop") s.autoBackdrop = toInt(0) != 0;
    else if (k == "is24Hour") s.is24Hour = toInt(1) != 0;
    else if (k == "showSeconds") s.showSeconds = toInt(1) != 0;
    else if (k == "ecoMode") s.ecoMode = toInt(0) != 0;
    else if (k == "palette") s.palette = static_cast<NeonPalette>(std::clamp(toInt(0), 0, static_cast<int>(NeonPalette::Count) - 1));
    else if (k == "autoPalette") s.autoPalette = toInt(0) != 0;
    else if (k == "scanlines") s.scanlines = toInt(1) != 0;
    else if (k == "hudMode") s.hudMode = static_cast<HudVisibilityMode>(std::clamp(toInt(1), 0, static_cast<int>(HudVisibilityMode::Count) - 1));
    else if (k == "buttonSound") s.buttonSound = toInt(1) != 0;
    else if (k == "xboxLayout") s.xboxLayout = toInt(0) != 0;
    else if (k == "timerTotalSec") timerTotalSec = std::clamp(toInt(300), 10, 5940);
    else if (k == "timerSound") timerSound = static_cast<AlarmSoundId>(std::clamp(toInt(0), 0, static_cast<int>(AlarmSoundId::Count) - 1));
    else if (k == "weatherName") weatherLoc.name = v;
    else if (k == "weatherCountry") weatherLoc.country = v;
    else if (k == "weatherLat") { try { weatherLoc.latitude = std::stod(v); } catch (...) {} }
    else if (k == "weatherLng") { try { weatherLoc.longitude = std::stod(v); } catch (...) {} }
    else if (k == "alarmsSaved") hasAlarmsSection = (toInt(0) != 0);
    else if (k == "citiesSaved") hasCitiesSection = (toInt(0) != 0);
    else if (k == "alarm") {
      hasAlarmsSection = true;
      std::stringstream ss(v);
      std::string p[6];
      for (int i = 0; i < 6; ++i) std::getline(ss, p[i], '|');
      AlarmItem item;
      item.id = "alarm-" + std::to_string(loadedAlarms.size() + 1);
      item.hour = std::clamp(parseIntSafe(p[0], 7), 0, 23);
      item.minute = std::clamp(parseIntSafe(p[1], 0), 0, 59);
      item.enabled = (p[2] == "1");
      item.sound = static_cast<AlarmSoundId>(std::clamp(parseIntSafe(p[3], 0), 0, static_cast<int>(AlarmSoundId::Count) - 1));
      for (int d = 0; d < 7; ++d) {
        item.days[d] = (d < static_cast<int>(p[4].size()) && p[4][d] == '1');
      }
      if (!p[5].empty()) item.label = p[5];
      loadedAlarms.push_back(item);
    } else if (k == "city") {
      hasCitiesSection = true;
      std::stringstream ss(v);
      std::string p[6];
      for (int i = 0; i < 6; ++i) std::getline(ss, p[i], '|');
      if (!p[0].empty() && !p[1].empty()) {
        WorldCity c;
        c.id = p[0];
        c.name = p[1];
        c.country = p[2];
        c.utcOffsetMinutes = parseIntSafe(p[3], 0);
        try { c.lat = std::stof(p[4]); } catch (...) {}
        try { c.lng = std::stof(p[5]); } catch (...) {}
        loadedCities.push_back(c);
      }
    }
  }
  if (hasAlarmsSection) alarms = loadedAlarms;
  if (hasCitiesSection && !loadedCities.empty()) cities = loadedCities;
}

void SaveSettings(const std::string& path, const ClockSettings& s,
                  const std::vector<AlarmItem>& alarms, const std::vector<WorldCity>& cities,
                  const WeatherLocation& weatherLoc, int timerTotalSec, AlarmSoundId timerSound) {
  std::string tmpPath = path + ".tmp";
  {
    std::ofstream out(tmpPath, std::ios::trunc);
    if (!out.is_open()) return;
    out << "clockStyle=" << static_cast<int>(s.clockStyle) << "\n";
    out << "backdropStyle=" << static_cast<int>(s.backdropStyle) << "\n";
    out << "autoBackdrop=" << (s.autoBackdrop ? 1 : 0) << "\n";
    out << "is24Hour=" << (s.is24Hour ? 1 : 0) << "\n";
    out << "showSeconds=" << (s.showSeconds ? 1 : 0) << "\n";
    out << "ecoMode=" << (s.ecoMode ? 1 : 0) << "\n";
    out << "palette=" << static_cast<int>(s.palette) << "\n";
    out << "autoPalette=" << (s.autoPalette ? 1 : 0) << "\n";
    out << "scanlines=" << (s.scanlines ? 1 : 0) << "\n";
    out << "hudMode=" << static_cast<int>(s.hudMode) << "\n";
    out << "buttonSound=" << (s.buttonSound ? 1 : 0) << "\n";
    out << "xboxLayout=" << (s.xboxLayout ? 1 : 0) << "\n";
    out << "timerTotalSec=" << timerTotalSec << "\n";
    out << "timerSound=" << static_cast<int>(timerSound) << "\n";
    out << "weatherName=" << weatherLoc.name << "\n";
    out << "weatherCountry=" << weatherLoc.country << "\n";
    out << "weatherLat=" << weatherLoc.latitude << "\n";
    out << "weatherLng=" << weatherLoc.longitude << "\n";
    out << "alarmsSaved=1\n";
    for (const auto& a : alarms) {
      out << "alarm=" << a.hour << "|" << a.minute << "|" << (a.enabled ? 1 : 0) << "|"
          << static_cast<int>(a.sound) << "|";
      for (int d = 0; d < 7; ++d) out << (a.days[d] ? '1' : '0');
      out << "|" << a.label << "\n";
    }
    out << "citiesSaved=1\n";
    for (const auto& c : cities) {
      out << "city=" << c.id << "|" << c.name << "|" << c.country << "|"
          << c.utcOffsetMinutes << "|" << c.lat << "|" << c.lng << "\n";
    }
    out.flush();
    if (!out.good()) return;
  }
  std::rename(tmpPath.c_str(), path.c_str());
}

} // namespace neon85
