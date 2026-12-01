#pragma once

#include "types.hpp"
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace neon85 {

std::string MapWmoCodeLabel(int code);
std::string MapWmoCodeKind(int code); // clear, partly, cloudy, rain, storm, fog, snow
std::vector<WeatherLocation> PresetWeatherCities();

class WeatherClient {
public:
  WeatherClient();
  ~WeatherClient();

  void RequestFetch(const WeatherLocation& loc);
  bool IsLoading() const { return loading_.load(); }
  std::string LastError() const;
  WeatherData CurrentData() const;

private:
  mutable std::mutex mutex_;
  std::atomic<bool> loading_{false};
  std::atomic<uint64_t> requestSeq_{0};
  WeatherData data_;
  std::string error_;
};

} // namespace neon85
