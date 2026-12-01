#include "lunar_calendar.hpp"

#include <cmath>

namespace neon85 {

namespace {

constexpr double kPi = 3.14159265358979323846;

const char* kCan[10] = {"Giáp", "Ất", "Bính", "Đinh", "Mậu", "Kỷ", "Canh", "Tân", "Nhâm", "Quý"};
const char* kChi[12] = {"Tý", "Sửu", "Dần", "Mão", "Thìn", "Tỵ", "Ngọ", "Mùi", "Thân", "Dậu", "Tuất", "Hợi"};
const char* kChiMonthOrder[12] = {"Dần", "Mão", "Thìn", "Tỵ", "Ngọ", "Mùi", "Thân", "Dậu", "Tuất", "Hợi", "Tý", "Sửu"};

const char* kTietKhi[24] = {
    "Xuân Phân", "Thanh Minh", "Cốc Vũ", "Lập Hạ", "Tiểu Mãn", "Mang Chủng",
    "Hạ Chí", "Tiểu Thử", "Đại Thử", "Lập Thu", "Xử Thử", "Bạch Lộ",
    "Thu Phân", "Hàn Lộ", "Sương Giáng", "Lập Đông", "Tiểu Tuyết", "Đại Tuyết",
    "Đông Chí", "Tiểu Hàn", "Đại Hàn", "Lập Xuân", "Vũ Thủy", "Kinh Trập",
};

int GetNewMoonDay(int k, double timeZone) {
  double T = static_cast<double>(k) / 1236.85;
  double T2 = T * T;
  double T3 = T2 * T;
  double dr = kPi / 180.0;
  double jd1 = 2415020.75933 + 29.53058868 * k + 0.0001178 * T2 - 0.000000155 * T3;
  jd1 += 0.00033 * std::sin((166.56 + 132.87 * T - 0.009173 * T2) * dr);
  double M = 359.2242 + 29.10535608 * k - 0.0000333 * T2 - 0.00000347 * T3;
  double Mpr = 306.0253 + 385.81691806 * k + 0.0107306 * T2 + 0.00001236 * T3;
  double F = 21.2964 + 390.67050646 * k - 0.0016528 * T2 - 0.00000239 * T3;
  double c1 = (0.1734 - 0.000393 * T) * std::sin(M * dr) + 0.0021 * std::sin(2.0 * dr * M);
  c1 -= 0.4068 * std::sin(Mpr * dr) + 0.0161 * std::sin(dr * 2.0 * Mpr);
  c1 -= 0.0004 * std::sin(dr * 3.0 * Mpr);
  c1 += 0.0104 * std::sin(dr * 2.0 * F) - 0.0051 * std::sin(dr * (M + Mpr));
  c1 -= 0.0074 * std::sin(dr * (M - Mpr)) + 0.0004 * std::sin(dr * (2.0 * F + M));
  c1 -= 0.0004 * std::sin(dr * (2.0 * F - M)) - 0.0006 * std::sin(dr * (2.0 * F + Mpr));
  c1 += 0.001 * std::sin(dr * (2.0 * F - Mpr)) + 0.0005 * std::sin(dr * (2.0 * Mpr + M));
  double deltat = (T < -11.0)
                      ? (0.001 + 0.000839 * T + 0.0002261 * T2 - 0.00000845 * T3 - 0.000000081 * T * T3)
                      : (-0.000278 + 0.000265 * T + 0.000262 * T2);
  double jdNew = jd1 + c1 - deltat;
  return static_cast<int>(std::floor(jdNew + 0.5 + timeZone / 24.0));
}

double GetSunLongitudeDeg(double jdn, double timeZone) {
  double T = (jdn - 2451545.5 - timeZone / 24.0) / 36525.0;
  double T2 = T * T;
  double dr = kPi / 180.0;
  double M = 357.5291 + 35999.0503 * T - 0.0001559 * T2 - 0.00000048 * T * T2;
  double L0 = 280.46645 + 36000.76983 * T + 0.0003032 * T2;
  double DL = (1.9146 - 0.004817 * T - 0.000014 * T2) * std::sin(dr * M);
  DL += (0.019993 - 0.000101 * T) * std::sin(dr * 2.0 * M) + 0.00029 * std::sin(dr * 3.0 * M);
  double L = (L0 + DL) * dr;
  L -= kPi * 2.0 * std::floor(L / (kPi * 2.0));
  return (L / kPi) * 180.0;
}

int GetSunLongitudeSector(int dayNumber, double timeZone) {
  return static_cast<int>(std::floor(GetSunLongitudeDeg(dayNumber + 0.5, timeZone) / 30.0));
}

int GetLunarMonth11(int yy, double timeZone) {
  int off = JdFromDate(31, 12, yy) - 2415021;
  int k = static_cast<int>(std::floor(off / 29.530588853));
  int nm = GetNewMoonDay(k, timeZone);
  if (GetSunLongitudeSector(nm, timeZone) >= 9) {
    nm = GetNewMoonDay(k - 1, timeZone);
  }
  return nm;
}

int GetLeapMonthOffset(int a11, double timeZone) {
  int k = static_cast<int>(std::floor((a11 - 2415021.076998695) / 29.530588853 + 0.5));
  int last = 0;
  int i = 1;
  int arc = GetSunLongitudeSector(GetNewMoonDay(k + i, timeZone), timeZone);
  do {
    last = arc;
    i++;
    arc = GetSunLongitudeSector(GetNewMoonDay(k + i, timeZone), timeZone);
  } while (arc != last && i < 14);
  return i - 1;
}

std::string GetHolidayLabel(int solarDay, int solarMonth, int lunarDay, int lunarMonth, bool isLeap) {
  if (!isLeap) {
    if (lunarMonth == 1 && lunarDay >= 1 && lunarDay <= 3) return "Tết Nguyên Đán";
    if (lunarMonth == 1 && lunarDay == 15) return "Rằm Tháng Giêng";
    if (lunarMonth == 3 && lunarDay == 10) return "Giỗ Tổ Hùng Vương";
    if (lunarMonth == 4 && lunarDay == 15) return "Lễ Phật Đản";
    if (lunarMonth == 5 && lunarDay == 5) return "Tết Đoan Ngọ";
    if (lunarMonth == 7 && lunarDay == 15) return "Lễ Vu Lan";
    if (lunarMonth == 8 && lunarDay == 15) return "Tết Trung Thu";
    if (lunarMonth == 10 && lunarDay == 15) return "Tết Hạ Nguyên";
    if (lunarMonth == 12 && lunarDay == 23) return "Ông Công Ông Táo";
    if (lunarMonth == 12 && lunarDay >= 29) return "Tất Niên";
  }

  if (solarMonth == 1 && solarDay == 1) return "Tết Dương Lịch";
  if (solarMonth == 2 && solarDay == 14) return "Lễ Tình Nhân";
  if (solarMonth == 3 && solarDay == 8) return "Quốc Tế Phụ Nữ";
  if (solarMonth == 4 && solarDay == 30) return "Ngày Giải Phóng Miền Nam";
  if (solarMonth == 5 && solarDay == 1) return "Quốc Tế Lao Động";
  if (solarMonth == 6 && solarDay == 1) return "Quốc Tế Thiếu Nhi";
  if (solarMonth == 9 && solarDay == 2) return "Quốc Khánh Việt Nam";
  if (solarMonth == 10 && solarDay == 20) return "Phụ Nữ Việt Nam";
  if (solarMonth == 11 && solarDay == 20) return "Ngày Nhà Giáo Việt Nam";
  if (solarMonth == 12 && solarDay == 25) return "Lễ Giáng Sinh";

  return "";
}

} // namespace

int JdFromDate(int dd, int mm, int yy) {
  int a = (14 - mm) / 12;
  int y = yy + 4800 - a;
  int m = mm + 12 * a - 3;
  int jd = dd + (153 * m + 2) / 5 + 365 * y + y / 4 - y / 100 + y / 400 - 32045;
  if (jd < 2299161) {
    jd = dd + (153 * m + 2) / 5 + 365 * y + y / 4 - 32083;
  }
  return jd;
}

VietnameseLunarDate GetVietnameseLunarDate(int dd, int mm, int yy) {
  constexpr double kTimeZone = 7.0;
  int dayNumber = JdFromDate(dd, mm, yy);
  int k = static_cast<int>(std::floor((dayNumber - 2415021.076998695) / 29.530588853));
  int monthStart = GetNewMoonDay(k + 1, kTimeZone);
  if (monthStart > dayNumber) {
    monthStart = GetNewMoonDay(k, kTimeZone);
  }
  int nextMonthStart = GetNewMoonDay(
      static_cast<int>(std::floor((monthStart - 2415021.076998695) / 29.530588853 + 0.5)) + 1,
      kTimeZone);
  int monthLength = (nextMonthStart - monthStart >= 30) ? 30 : 29;

  int a11 = GetLunarMonth11(yy, kTimeZone);
  int b11 = a11;
  int lunarYear = yy;
  if (a11 >= monthStart) {
    lunarYear = yy;
    a11 = GetLunarMonth11(yy - 1, kTimeZone);
  } else {
    lunarYear = yy + 1;
    b11 = GetLunarMonth11(yy + 1, kTimeZone);
  }

  int lunarDay = dayNumber - monthStart + 1;
  int diff = (monthStart - a11) / 29;
  bool isLeap = false;
  int lunarMonth = diff + 11;

  if (b11 - a11 > 365) {
    int leapMonthDiff = GetLeapMonthOffset(a11, kTimeZone);
    if (diff >= leapMonthDiff) {
      lunarMonth = diff + 10;
      if (diff == leapMonthDiff) isLeap = true;
    }
  }
  if (lunarMonth > 12) lunarMonth -= 12;
  if (lunarMonth >= 11 && diff < 4) lunarYear -= 1;

  auto modPos = [](int val, int m) { return ((val % m) + m) % m; };

  VietnameseLunarDate res;
  res.day = lunarDay;
  res.month = lunarMonth;
  res.year = lunarYear;
  res.isLeap = isLeap;
  res.monthLength = monthLength;
  res.jd = dayNumber;
  res.canChiYear = std::string(kCan[modPos(lunarYear + 6, 10)]) + " " + kChi[modPos(lunarYear + 8, 12)];
  res.canChiMonth = std::string(kCan[modPos(lunarYear * 12 + lunarMonth + 3, 10)]) + " " +
                    kChiMonthOrder[modPos(lunarMonth - 1, 12)];
  res.canChiDay = std::string(kCan[modPos(dayNumber + 9, 10)]) + " " + kChi[modPos(dayNumber + 1, 12)];

  double sunDeg = GetSunLongitudeDeg(dayNumber + 0.5, kTimeZone);
  int tkIdx = static_cast<int>(std::floor(std::fmod(std::fmod(sunDeg, 360.0) + 360.0, 360.0) / 15.0)) % 24;
  res.tietKhi = kTietKhi[tkIdx];
  res.holidayLabel = GetHolidayLabel(dd, mm, lunarDay, lunarMonth, isLeap);
  return res;
}

std::string GetLunarMonthShortLabel(int month) {
  if (month == 1) return "Giêng";
  if (month == 12) return "Chạp";
  return std::to_string(month);
}

} // namespace neon85
