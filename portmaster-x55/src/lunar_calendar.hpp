#pragma once

#include <string>

namespace neon85 {

struct VietnameseLunarDate {
  int day = 1;
  int month = 1;
  int year = 2026;
  bool isLeap = false;
  int monthLength = 30;
  int jd = 0;
  std::string canChiYear;
  std::string canChiMonth;
  std::string canChiDay;
  std::string tietKhi;
  std::string holidayLabel;
};

int JdFromDate(int dd, int mm, int yy);
VietnameseLunarDate GetVietnameseLunarDate(int dd, int mm, int yy);
std::string GetLunarMonthShortLabel(int month);

} // namespace neon85
