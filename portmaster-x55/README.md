# NEON85 — X55 Native Edition (C++17 · SDL2 · OpenGL ES 3.0 · PortMaster)

Phiên bản **Native C++17** tối ưu chuyên biệt cho **Powkiddy X55 (RK3566 / Mali-G52 / ROCKNIX 1280×720)** theo chuẩn **PortMaster**, loại bỏ hoàn toàn gánh nặng trình duyệt để đạt **60 FPS khóa cứng**, tiêu thụ chỉ ~40–80 MB RAM và mát máy hơn rõ rệt.

---

## 1. Kiến trúc mã nguồn (`/portmaster-x55`)

- `src/main.cpp` — Vòng lặp SDL2 + OpenGL ES 3.0, nhận tay cầm X55 (`SDL_GameController`), cần analog trái, bàn phím, chuột & màn hình cảm ứng.
- `src/shader_backdrop.cpp` — 14 phông nền động chạy thẳng bằng GLSL Fragment Shader trên GPU Mali-G52 + 2-pass blur FBO cho hiệu ứng kính mờ.
- `src/ui_renderer.cpp` — Vẽ bo góc SDF, kính mờ từ FBO blur, chữ tiếng Việt UTF-8 sắc nét qua FreeType2.
- `src/clock_faces.cpp` — Đầy đủ 10 mặt đồng hồ (`Digital`, `Segment`, `Flip`, `Analog`, `Matrix`, `Radar`, `GlassDual`, `GlassCrystal`, `FallingBars`, `Minimal`).
- `src/views.cpp` — Lịch Vạn Niên Âm-Dương, Bấm giờ (nhớ ngầm), Đếm lùi (nhớ ngầm), Báo thức, Giờ quốc tế + Bản đồ, Thời tiết Open-Meteo, Menu Cài đặt, Hướng dẫn phím + About.
- `src/lunar_calendar.cpp` — Thuật toán lịch Âm Việt Nam UTC+7 (Can Chi, 24 Tiết Khí, Ngày lễ).
- `src/audio_engine.cpp` — `miniaudio` phát trực tiếp file `.mp3 / .ogg / .wav / .flac` trong `audio/`, tự động fallback sang bộ tổng hợp Synth nếu chưa có file rời.
- `src/weather_client.cpp` — Gọi API Open-Meteo bất đồng bộ bằng `libcurl`.
- `portmaster/NEON85.sh` & `portmaster/package_portmaster.sh` — Script khởi chạy & đóng gói `.zip` chuẩn PortMaster.

---

## 2. Chuẩn bị & Biên dịch (Build) cho X55 (`aarch64`)

### Cách nhanh nhất (Khuyên dùng): Tự động Build trên GitHub — Không cần cài Linux/CMake
Dự án đã có sẵn file **GitHub Actions** tại `.github/workflows/build-x55-portmaster.yml`. Bạn chỉ cần tải mã nguồn lên GitHub (xem chi tiết tại `HUONG_DAN_GITHUB_X55.md` ở thư mục gốc), chờ 2–4 phút rồi vào mục **Releases** (hoặc **Actions**) tải thẳng **`NEON85_PortMaster_X55.zip`** (đã tự nhúng sẵn font tiếng Việt `NotoSans` và file chạy `neon85` tối ưu cho RK3566).

### Cách thủ công: Biên dịch trên PC Linux / WSL2 (Windows) / Docker

Cài đặt toolchain hoặc chạy trong container Ubuntu 22.04 `arm64`:

```bash
sudo apt update
sudo apt install -y build-essential cmake pkg-config zip curl ca-certificates \
  libsdl2-dev libfreetype-dev libgles2-mesa-dev libegl1-mesa-dev fonts-noto-core
```

Di chuyển vào thư mục `portmaster-x55/` và chạy:

```bash
cmake -B build-aarch64 -DX55_OPTIMIZE_RK3566=ON
cmake --build build-aarch64 -j$(nproc)
strip build-aarch64/neon85
```

> **Lưu ý về `miniaudio.h`:** File `CMakeLists.txt` sẽ tự động tải `third_party/miniaudio.h` nếu máy đang có mạng. Nếu build offline, tải file `miniaudio.h` từ `https://raw.githubusercontent.com/mackron/miniaudio/master/miniaudio.h` đặt vào `portmaster-x55/third_party/miniaudio.h`.

---

## 3. Đóng gói thành file cài đặt chuẩn PortMaster

Sau khi build ra file thực thi `build-aarch64/neon85`, chạy script đóng gói:

```bash
chmod +x portmaster/package_portmaster.sh
./portmaster/package_portmaster.sh
```

Script sẽ tự tạo gói **`NEON85_PortMaster_X55.zip`** với cấu trúc chuẩn (tự động đóng gói kèm font tiếng Việt):

```text
NEON85_PortMaster_X55.zip
├── NEON85.sh
└── neon85/
    ├── neon85              (file chạy native aarch64)
    ├── conf/               (lưu TOÀN BỘ cài đặt, báo thức, cache Mesa/XDG)
    ├── fonts/              (chứa ChakraPetch-Regular.ttf, ChakraPetch-Bold.ttf, Orbitron-Bold.ttf hoặc NotoSans)
    └── audio/
        ├── music/          (tự chép nhạc nền .mp3/.ogg/.wav/.flac)
        └── alarms/         (tự chép chuông báo thức .mp3/.ogg/.wav/.flac)
```

---

## 4. Cài đặt lên Powkiddy X55 & Gỡ bỏ sạch 100%

1. Giải nén **`NEON85_PortMaster_X55.zip`** vào thư mục Ports của thẻ nhớ ROCKNIX:
   - `/storage/roms/ports/` (sau khi giải nén sẽ có `/storage/roms/ports/NEON85.sh` và thư mục `/storage/roms/ports/neon85/`).
2. Trên máy X55, vào mục **Ports** và mở **NEON85** (hoặc chọn `Update Gamelists` nếu chưa thấy).
3. **Lưu trữ khép kín — Xóa app là sạch toàn bộ**:
   Cả `NEON85.sh` lẫn file thực thi `neon85` đều cô lập hoàn toàn `HOME`, `XDG_*`, `MESA_SHADER_CACHE_DIR`, file cài đặt `neon85_settings.cfg` và `log.txt` vào bên trong `ports/neon85/conf/`. App **không** ghi bất kỳ dữ liệu nào vào hệ thống ROCKNIX (`/storage/.config`, `/storage/.cache`, v.v.). Muốn xóa hoàn toàn chỉ cần xóa `NEON85.sh` và thư mục `neon85/` là sạch 100%.

---

## 5. Tự thay nhạc nền & chuông báo thức trên thẻ nhớ

Chỉ cần chép file `.mp3`, `.ogg`, `.wav` hoặc `.flac` vào đúng thư mục và đặt đúng tên:

- **Nhạc nền** (`ports/neon85/audio/music/`):
  `grid`, `warp`, `wave`, `rain`, `aurora`, `fluid`, `ribbon`, `bubbles`, `matrix`, `highway`, `tunnel`, `fireflies`, `prism`, `void`
  *(Ví dụ: `ports/neon85/audio/music/grid.mp3`)*
- **Chuông báo thức** (`ports/neon85/audio/alarms/`):
  `outrun`, `laser`, `midnight`, `crystal`, `quartz`
  *(Ví dụ: `ports/neon85/audio/alarms/outrun.mp3`)*

Nếu không có file rời, app sẽ tự động dùng âm thanh Synth mặc định.

---

## 6. Sơ đồ phím điều khiển trên X55

- **L1 / R1**: Chuyển 6 chế độ (`Đồng Hồ`, `Lịch`, `Bấm Giờ`, `Đếm Lùi`, `Báo Thức`, `Quốc Tế`)
- **L2 / R2**: Đổi nhanh **Phông nền** (`L2`) và **Bảng màu Neon** (`R2`)
- **START / SELECT**: Mở Cài đặt (`START`) / Thoát ứng dụng (`SELECT`)
- **Màn hình Đồng hồ chính**:
  - `← / →`: Đổi 10 kiểu đồng hồ
  - `↑`: Mở Thời tiết toàn màn hình
  - `↓`: Mở nhanh Hướng dẫn phím & About
  - `X`: Chuyển đổi nhanh `12H / 24H`
  - `B`: Đổi 3 chế độ ẩn/hiện thanh điều khiển (`Luôn hiện` / `Tự động ẩn` / `Ẩn hoàn toàn`)
  - `A`: Bật/tắt nhạc nền & âm phím
  - `Y`: Bật/tắt chế độ Tiết kiệm pin (`Eco`)
- **Ở các màn chức năng (`Lịch`, `Bấm giờ`, `Đếm lùi`, `Báo thức`, `Quốc tế`, `Thời tiết`)**:
  - `B`: Quay lại màn hình Đồng hồ chính (Bấm giờ và Đếm lùi vẫn chạy ngầm và nhớ kết quả cho tới khi bấm `Đặt lại [Y]`).
