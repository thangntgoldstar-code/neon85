#include "weather_client.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <sstream>
#include <thread>

namespace neon85 {

namespace {

// Load libcurl.so.4 dynamically at runtime via dlopen so builds on Ubuntu/Debian
// never fail on ROCKNIX/Buildroot due to CURL_OPENSSL_4 symbol version tags.
struct DynCurl {
  void* handle = nullptr;
  void* (*easy_init)() = nullptr;
  int (*easy_setopt)(void*, int, ...) = nullptr;
  int (*easy_perform)(void*) = nullptr;
  int (*easy_getinfo)(void*, int, ...) = nullptr;
  void (*easy_cleanup)(void*) = nullptr;

  DynCurl() {
    handle = dlopen("libcurl.so.4", RTLD_LAZY);
    if (!handle) handle = dlopen("libcurl.so", RTLD_LAZY);
    if (!handle) return;
    easy_init = reinterpret_cast<void* (*)()>(dlsym(handle, "curl_easy_init"));
    easy_setopt = reinterpret_cast<int (*)(void*, int, ...)>(dlsym(handle, "curl_easy_setopt"));
    easy_perform = reinterpret_cast<int (*)(void*)>(dlsym(handle, "curl_easy_perform"));
    easy_getinfo = reinterpret_cast<int (*)(void*, int, ...)>(dlsym(handle, "curl_easy_getinfo"));
    easy_cleanup = reinterpret_cast<void (*)(void*)>(dlsym(handle, "curl_easy_cleanup"));
  }

  ~DynCurl() {
    if (handle) dlclose(handle);
  }

  bool Valid() const {
    return handle && easy_init && easy_setopt && easy_perform && easy_getinfo && easy_cleanup;
  }
};

// Standard stable libcurl numeric constants
constexpr int kCurlOptUrl = 10002;
constexpr int kCurlOptWriteFunction = 20011;
constexpr int kCurlOptWriteData = 10001;
constexpr int kCurlOptTimeout = 13;
constexpr int kCurlOptFollowLocation = 52;
constexpr int kCurlInfoResponseCode = 0x200002;

size_t CurlWriteCallback(void* contents, size_t size, size_t nmemb, void* userp) {
  size_t total = size * nmemb;
  auto* buf = static_cast<std::string*>(userp);
  buf->append(static_cast<const char*>(contents), total);
  return total;
}

bool HttpGetUrl(const char* url, std::string& outBody) {
  static DynCurl curlApi;
  if (curlApi.Valid()) {
    void* curl = curlApi.easy_init();
    if (curl) {
      long httpCode = 0;
      curlApi.easy_setopt(curl, kCurlOptUrl, url);
      curlApi.easy_setopt(curl, kCurlOptWriteFunction, CurlWriteCallback);
      curlApi.easy_setopt(curl, kCurlOptWriteData, &outBody);
      curlApi.easy_setopt(curl, kCurlOptTimeout, 8L);
      curlApi.easy_setopt(curl, kCurlOptFollowLocation, 1L);
      int res = curlApi.easy_perform(curl);
      curlApi.easy_getinfo(curl, kCurlInfoResponseCode, &httpCode);
      curlApi.easy_cleanup(curl);
      if (res == 0 && httpCode >= 200 && httpCode < 300 && !outBody.empty()) {
        return true;
      }
      outBody.clear();
    }
  }

  // Safe fallback via system curl binary (URL contains only formatted lat/lon floats)
  std::string cmd = std::string("curl -fsSL --max-time 8 \"") + url + "\" 2>/dev/null";
  FILE* fp = popen(cmd.c_str(), "r");
  if (!fp) return false;
  char chunk[4096];
  while (size_t n = std::fread(chunk, 1, sizeof(chunk), fp)) {
    outBody.append(chunk, n);
  }
  int rc = pclose(fp);
  return rc == 0 && !outBody.empty();
}

bool FindObjectRange(const std::string& json, const std::string& key, size_t& outStart, size_t& outEnd) {
  std::string needle = "\"" + key + "\"";
  size_t pos = json.find(needle);
  if (pos == std::string::npos) return false;
  pos = json.find('{', pos + needle.size());
  if (pos == std::string::npos) return false;
  int depth = 0;
  for (size_t i = pos; i < json.size(); ++i) {
    if (json[i] == '{') depth++;
    else if (json[i] == '}') {
      depth--;
      if (depth == 0) {
        outStart = pos;
        outEnd = i + 1;
        return true;
      }
    }
  }
  return false;
}

double ExtractNumber(const std::string& block, const std::string& key, double fallback) {
  std::string needle = "\"" + key + "\"";
  size_t pos = block.find(needle);
  if (pos == std::string::npos) return fallback;
  pos = block.find(':', pos + needle.size());
  if (pos == std::string::npos) return fallback;
  pos++;
  while (pos < block.size() && (block[pos] == ' ' || block[pos] == '\t')) pos++;
  if (pos >= block.size()) return fallback;
  char* endPtr = nullptr;
  double val = std::strtod(block.c_str() + pos, &endPtr);
  return (endPtr != block.c_str() + pos) ? val : fallback;
}

std::vector<std::string> ExtractStringArray(const std::string& block, const std::string& key) {
  std::vector<std::string> out;
  std::string needle = "\"" + key + "\"";
  size_t pos = block.find(needle);
  if (pos == std::string::npos) return out;
  pos = block.find('[', pos + needle.size());
  if (pos == std::string::npos) return out;
  size_t end = block.find(']', pos);
  if (end == std::string::npos) return out;

  size_t cur = pos + 1;
  while (cur < end) {
    size_t q1 = block.find('"', cur);
    if (q1 == std::string::npos || q1 >= end) break;
    size_t q2 = block.find('"', q1 + 1);
    if (q2 == std::string::npos || q2 >= end) break;
    out.push_back(block.substr(q1 + 1, q2 - q1 - 1));
    cur = q2 + 1;
  }
  return out;
}

std::vector<double> ExtractNumberArray(const std::string& block, const std::string& key) {
  std::vector<double> out;
  std::string needle = "\"" + key + "\"";
  size_t pos = block.find(needle);
  if (pos == std::string::npos) return out;
  pos = block.find('[', pos + needle.size());
  if (pos == std::string::npos) return out;
  size_t end = block.find(']', pos);
  if (end == std::string::npos) return out;

  std::stringstream ss(block.substr(pos + 1, end - pos - 1));
  std::string item;
  while (std::getline(ss, item, ',')) {
    try {
      out.push_back(std::stod(item));
    } catch (...) {
      out.push_back(0.0);
    }
  }
  return out;
}

} // namespace

std::string MapWmoCodeLabel(int code) {
  if (code == 0) return "Trời quang đãng";
  if (code == 1 || code == 2) return "Ít mây";
  if (code == 3) return "Nhiều mây";
  if (code == 45 || code == 48) return "Sương mù";
  if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) return "Có mưa";
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return "Tuyết rơi";
  if (code >= 95) return "Mưa dông";
  return "Ổn định";
}

std::string MapWmoCodeKind(int code) {
  if (code == 0) return "clear";
  if (code == 1 || code == 2) return "partly";
  if (code == 3) return "cloudy";
  if (code == 45 || code == 48) return "fog";
  if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) return "rain";
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return "snow";
  if (code >= 95) return "storm";
  return "partly";
}

std::vector<WeatherLocation> PresetWeatherCities() {
  return {
      {"TP. Hồ Chí Minh", "Việt Nam", 10.8231, 106.6297},
      {"Hà Nội", "Việt Nam", 21.0285, 105.8542},
      {"Đà Nẵng", "Việt Nam", 16.0544, 108.2022},
      {"Tokyo", "Nhật Bản", 35.6762, 139.6503},
      {"Seoul", "Hàn Quốc", 37.5665, 126.9780},
      {"New York", "Hoa Kỳ", 40.7128, -74.0060},
  };
}

WeatherClient::WeatherClient() = default;
WeatherClient::~WeatherClient() = default;

void WeatherClient::RequestFetch(const WeatherLocation& loc) {
  uint64_t seq = ++requestSeq_;
  loading_.store(true);

  std::thread([this, loc, seq]() {
    char url[512];
    std::snprintf(
        url, sizeof(url),
        "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
        "&current=temperature_2m,relative_humidity_2m,apparent_temperature,is_day,weather_code,wind_speed_10m"
        "&daily=weather_code,temperature_2m_max,temperature_2m_min&forecast_days=5&timezone=auto",
        loc.latitude, loc.longitude);

    std::string body;
    bool ok = HttpGetUrl(url, body);

    if (seq != requestSeq_.load()) return;

    if (!ok || body.empty()) {
      std::lock_guard<std::mutex> lock(mutex_);
      error_ = "Không thể tải dữ liệu thời tiết";
      loading_.store(false);
      return;
    }

    size_t cStart = 0, cEnd = 0;
    size_t dStart = 0, dEnd = 0;
    if (!FindObjectRange(body, "current", cStart, cEnd)) {
      std::lock_guard<std::mutex> lock(mutex_);
      error_ = "Dữ liệu thời tiết không hợp lệ";
      loading_.store(false);
      return;
    }

    std::string curBlock = body.substr(cStart, cEnd - cStart);
    WeatherData parsed;
    parsed.valid = true;
    parsed.locationName = loc.name;
    parsed.temperature = static_cast<int>(std::lround(ExtractNumber(curBlock, "temperature_2m", 28.0)));
    parsed.apparentTemperature = static_cast<int>(std::lround(ExtractNumber(curBlock, "apparent_temperature", 30.0)));
    parsed.humidity = static_cast<int>(std::lround(ExtractNumber(curBlock, "relative_humidity_2m", 70.0)));
    parsed.windSpeed = static_cast<int>(std::lround(ExtractNumber(curBlock, "wind_speed_10m", 10.0)));
    parsed.weatherCode = static_cast<int>(std::lround(ExtractNumber(curBlock, "weather_code", 0.0)));
    parsed.isDay = ExtractNumber(curBlock, "is_day", 1.0) > 0.5;

    if (FindObjectRange(body, "daily", dStart, dEnd)) {
      std::string dailyBlock = body.substr(dStart, dEnd - dStart);
      auto dates = ExtractStringArray(dailyBlock, "time");
      auto codes = ExtractNumberArray(dailyBlock, "weather_code");
      auto maxs = ExtractNumberArray(dailyBlock, "temperature_2m_max");
      auto mins = ExtractNumberArray(dailyBlock, "temperature_2m_min");
      size_t count = std::min<size_t>(5, dates.size());
      for (size_t i = 0; i < count; ++i) {
        WeatherForecastDay day;
        day.date = dates[i];
        day.weatherCode = (i < codes.size()) ? static_cast<int>(std::lround(codes[i])) : 0;
        day.tempMax = (i < maxs.size()) ? static_cast<int>(std::lround(maxs[i])) : 32;
        day.tempMin = (i < mins.size()) ? static_cast<int>(std::lround(mins[i])) : 24;
        parsed.daily.push_back(day);
      }
    }

    std::lock_guard<std::mutex> lock(mutex_);
    data_ = std::move(parsed);
    error_.clear();
    loading_.store(false);
  }).detach();
}

std::string WeatherClient::LastError() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return error_;
}

WeatherData WeatherClient::CurrentData() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return data_;
}

} // namespace neon85
