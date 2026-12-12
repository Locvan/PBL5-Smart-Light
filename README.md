# PBL5 - Smart Light IoT Project (ESP32-C3 + Sensors + Android App)

Dự án hoàn chỉnh gồm phần **Firmware nhúng trên ESP32-C3** (ESP-IDF v6.0.2) và **Ứng dụng di động Android** (ESP RainMaker Android) trong cùng một thư mục `Project_Final`.

---

## 1. Cấu trúc thư mục

```text
Project_Final/
├── device_firmware/
│   ├── components/                  # Driver dùng chung (light_driver WS2812B, button, app_wifi, app_storage)
│   ├── ota_binaries/                # File .bin & Insights .zip dựng sẵn cho demo OTA (v1.0 -> v1.1)
│   │   ├── smart_light_v1.0.bin
│   │   ├── smart_light_v1.0.zip
│   │   ├── smart_light_v1.1.bin
│   │   └── smart_light_v1.1.zip
│   └── smart_light/                 # Project firmware chính cho ESP32-C3 (ESP-IDF v6.0.2, mặc định v1.1)
│       ├── main/
│       │   ├── app_main.c           # Khởi tạo RainMaker, OTA, Schedule, Scenes & đăng ký params
│       │   ├── app_driver.c         # Điều khiển 8 LED WS2812B & nút nhấn (single/double/long press)
│       │   ├── app_sensors.c        # Đọc cảm biến BH1750 (I2C) + PIR AM312 (GPIO) & logic Auto Mode
│       │   ├── app_insights.c       # Tích hợp ESP Insights qua RainMaker MQTT & gửi metrics đèn/cảm biến
│       │   ├── app_pm.c             # Power Management (80MHz Active / 10MHz Light Sleep)
│       │   └── include/
│       │       ├── board_esp32c3_devkitc.h
│       │       ├── app_priv.h
│       │       ├── app_sensors.h
│       │       └── app_insights.h
│       ├── partitions.csv           # Bảng phân vùng OTA kép (1856K x 2) + coredump (64K)
│       └── sdkconfig.defaults
└── phone_app/
    └── esp-rainmaker-android/       # Mã nguồn Android App (clone từ ESP RainMaker Android)
```

---

## 2. Sơ đồ đấu nối phần cứng

| Linh kiện | Chân linh kiện | Nối vào ESP32-C3 | Ghi chú |
| :--- | :--- | :--- | :--- |
| **Thanh 8 LED WS2812B** | `5V` | `5V` (`VBUS`) | Cấp 5V, **không** cắm vào `3V3` |
| | `GND` | `GND` | Chung mass |
| | `DIN` | `GPIO3` | Nối trực tiếp (tín hiệu điều khiển RMT) |
| **Cảm biến ánh sáng GY-302 BH1750** | `VCC` | `3V3` | Nguồn 3.3V |
| | `GND` | `GND` | Chung mass |
| | `SDA` | `GPIO0` | I2C Data |
| | `SCL` | `GPIO1` | I2C Clock |
| | `ADDR` | `GND` *(hoặc để trống)* | Địa chỉ `0x23` (hỗ trợ tự dò cả `0x5C`) |
| **Cảm biến chuyển động PIR AM312** | `VCC` | `3V3` | Nguồn 3.3V |
| | `GND` | `GND` | Chung mass |
| | `OUT` | `GPIO6` | Xuất `HIGH` 3.3V khi có người |
| **Nút nhấn vật lý** | 2 chân nút | `GPIO9` & `GND` | Có thể dùng trực tiếp nút `BOOT` trên DevKit |

---

## 3. Tính năng hoạt động

### Trên Firmware (`smart_light`)
- **Điều khiển LED WS2812B (8 bóng):** Bật/tắt, chỉnh màu HSV (`Hue`, `Saturation`), độ sáng (`Brightness`), chế độ nhấp nháy (`Blink`), và chế độ cầu vồng mượt trên từng LED (`Rainbow`, có từ `v1.1`).
- **Chế độ tự động thông minh (`Auto Mode`):**
  - Tự bật đèn và **tự điều chỉnh độ sáng (Auto-dimming)** tỉ lệ nghịch với độ sáng phòng khi **có chuyển động (`Motion = true`)** và **ánh sáng môi trường thấp hơn ngưỡng (`Ambient Lux < Lux Threshold`)**.
  - Tự tắt đèn khi phòng đã đủ sáng vượt ngưỡng an toàn (hysteresis lớn, tránh tự tắt do ánh sáng của chính thanh LED) hoặc khi **không có chuyển động sau `Auto Off (s)` giây**.
  - Tự đồng bộ ngược `Power`, `Brightness`, `Auto Mode`, `Ambient Lux`, `Motion` lên App điện thoại.
- **Nút nhấn vật lý (`GPIO9`):**
  - **Nhấn 1 lần:** Bật/Tắt đèn bình thường (không làm thay đổi chế độ `Auto / Manual` hiện tại).
  - **Nhấn đúp (2 lần nhanh):** Chuyển đổi qua lại giữa chế độ **Thủ công (`Auto Mode = OFF`) $\leftrightarrow$ Tự động (`Auto Mode = ON`)** và đồng bộ lên App.
  - **Nhấn giữ ~2 giây:** In thống kê Power Management (`[POWER PROFILING STATS]`) ra Serial Monitor (không làm thay đổi đèn hay chế độ).
  - **Nhấn giữ ~6 giây:** Factory Reset để cấu hình lại Wi-Fi / BLE Provisioning.
- **Tính năng IoT mở rộng:** BLE Provisioning kèm QR Code, **Schedule** (hẹn giờ), **Scenes** (ngữ cảnh), **OTA (`OTA_USING_TOPICS`)**, **Power Management** (giảm xung/Light Sleep khi tắt đèn), và **ESP Insights** (gửi `Power`, `Brightness`, `Hue`, `Saturation`, `Ambient Lux`, `Motion`, `Auto Mode`, Heap/Wi-Fi metrics & Core Dump về ESP Insights Dashboard).

### Trên App Android (`phone_app/esp-rainmaker-android`)
App ESP RainMaker tự động dựng giao diện cho toàn bộ các tham số của thiết bị `Smart Light`:
- `Power`, `Brightness`, `Hue`, `Saturation`
- `Auto Mode` (công tắc bật/tắt tự động)
- `Ambient Lux` (hiển thị cường độ sáng thực tế)
- `Motion` (hiển thị trạng thái phát hiện người)
- `Lux Threshold` (thanh kéo `5 – 500 lx`, mặc định `150 lx`)
- `Auto Off (s)` (thanh kéo `5 – 120 s`, mặc định `30 s`)
- `Blink` (công tắc bật/tắt nhấp nháy)
- `Rainbow` (công tắc bật/tắt hiệu ứng cầu vồng 8 LED — xuất hiện sau khi OTA lên `v1.1`)
- Hỗ trợ Schedule, Scenes, Local Control, và Firmware OTA ngay trên App.

---

## 4. Hướng dẫn Build & Chạy

### A. Build & Nạp Firmware (ESP-IDF v6.0.2)
Mở terminal ESP-IDF v6.0.2 tại `Project_Final/device_firmware/smart_light`:
```bash
idf.py build
idf.py -p COMx erase-flash flash monitor
```
*(Thay `COMx` bằng cổng COM của ESP32-C3; dùng `erase-flash` ở lần đầu sau khi đổi bảng phân vùng `partitions.csv`, các lần sau chỉ cần `idf.py -p COMx flash monitor` và mở App quét mã QR hiện trên màn hình monitor để cấp Wi-Fi cho thiết bị).*

### B. Tải nhanh hoặc Build App Android (`phone_app/esp-rainmaker-android`)
- **Cài đặt nhanh từ file APK dựng sẵn:** Tải trực tiếp [SmartLight_v1.1.apk](https://github.com/Locvan/PBL5-Smart-Light/releases/download/v1.1/SmartLight_v1.1.apk) tại mục [Releases (v1.1)](https://github.com/Locvan/PBL5-Smart-Light/releases/tag/v1.1) về điện thoại Android để cài đặt và sử dụng ngay (đã cấu hình sẵn `Smart Light`, `security=1`, `transport=Both`, Local Control và OTA).
- **Hoặc tự build từ mã nguồn:**
1. Mở thư mục `phone_app/esp-rainmaker-android` bằng **Android Studio**.
2. Kiểm tra file `local.properties`:
   - Sửa `sdk.dir` trỏ đúng tới thư mục Android SDK trên máy bạn.
   - Đổi `appName=` thành tên app nhóm bạn muốn hiển thị trên điện thoại (ví dụ `Smart Light PBL5`).
   - Giữ nguyên `security=1` và `transport=Both` (khớp với `POP_TYPE_RANDOM` trong firmware).
3. Kết nối điện thoại Android (bật USB Debugging) hoặc build file `.apk` để cài đặt.

### C. Hướng dẫn Demo OTA Update (`v1.0` $\rightarrow$ `v1.1`)
Dự án có sẵn 2 bản firmware trong `device_firmware/ota_binaries/` để trình diễn cập nhật từ xa qua Cloud:
- **`smart_light_v1.0.bin` (`PROJECT_VER = 1.0`):** Bản nền đầy đủ cảm biến, nút nhấn, Auto Mode, `Blink`, Schedule, Scenes, Insights (chưa có `Rainbow`).
- **`smart_light_v1.1.bin` (`PROJECT_VER = 1.1`):** Bổ sung tính năng **`Rainbow`** chạy hiệu ứng cầu vồng mượt trên 8 LED WS2812B (`GPIO3`) và nút bật/tắt `Rainbow` trên App.

Các bước demo:
1. **Nạp bản `v1.0` ban đầu qua USB** (từ thư mục `device_firmware/smart_light` trong terminal ESP-IDF):
   - Lần đầu (xóa trắng flash, nạp bootloader + partition table + `v1.0`):
     ```bash
     esptool --chip esp32c3 -p COM4 erase-flash
     esptool --chip esp32c3 -p COM4 write-flash 0x0 build\bootloader\bootloader.bin 0x8000 build\partition_table\partition-table.bin 0x1a000 build\ota_data_initial.bin 0x20000 ..\ota_binaries\smart_light_v1.0.bin
     idf.py -p COM4 monitor
     ```
   - Hoặc nếu mạch đã có sẵn bootloader/Wi-Fi, chỉ cần đưa về `ota_0` và nạp `v1.0`:
     ```bash
     esptool --chip esp32c3 -p COM4 write-flash 0x1a000 build\ota_data_initial.bin 0x20000 ..\ota_binaries\smart_light_v1.0.bin
     idf.py -p COM4 monitor
     ```
   *(Thay `COM4` bằng cổng COM thực tế; dòng log khởi động sẽ hiện `=== Smart Light Firmware v1.0 ===`. Mở App Android quét QR nếu vừa `erase-flash`).*
2. **Đẩy bản `v1.1` qua OTA trên RainMaker Dashboard:**
   - Truy cập `https://dashboard.rainmaker.espressif.com` $\rightarrow$ mục **Firmware Images** $\rightarrow$ Upload `device_firmware/ota_binaries/smart_light_v1.1.bin`.
   - Tạo **OTA Job** trỏ tới thiết bị (Node) đang chạy `v1.0` và nhấn Start.
3. **Kiểm tra kết quả sau OTA:**
   - ESP32-C3 tự tải `v1.1` vào phân vùng `ota_1`, khởi động lại và in log `=== Smart Light Firmware v1.1 (Rainbow Ready) ===`.
   - Mở lại thiết bị trong App Android: xuất hiện thêm công tắc **`Rainbow`**; bật **`Rainbow`** để xem hiệu ứng cầu vồng chạy mượt trên 8 bóng LED.
