# ESP32 Bluetooth Audio Sink V1 (Auto-Reconnect + LED & Button)

Dự án này là một ứng dụng nhận âm thanh Bluetooth (A2DP Sink) chuyên nghiệp sử dụng ESP32. Mã nguồn đã được tối ưu hóa để tăng độ ổn định, hỗ trợ tự động kết nối lại thiết bị cũ và có giao diện điều khiển vật lý cơ bản.

## 🚀 Tính năng chính

- **A2DP Sink**: Nhận luồng âm thanh chất lượng cao từ Smartphone, Tablet hoặc PC.
- **AVRCP**: Hỗ trợ đồng bộ và điều khiển âm lượng trực tiếp từ thiết bị nguồn.
- **Auto-Reconnect**: Tự động lưu thiết bị đã kết nối gần nhất vào bộ nhớ Flash (NVS). Khi khởi động lại, ESP32 sẽ tự động tìm và kết nối lại với thiết bị này.
- **Trạng thái LED**: 
  - **Nhấp nháy (500ms ON/OFF)**: Đang ở chế độ chờ (Disconnected) hoặc đang tìm kiếm.
  - **Sáng liên tục**: Đã kết nối thành công (Connected).
- **Nút bấm đa năng**:
  - **Nhấn giữ (5 giây)**: Ngắt kết nối hiện tại và tạm tắt tự động kết nối lại để cho phép thiết bị mới ghép đôi.
- **Đầu ra âm thanh linh hoạt**: Hỗ trợ I2S DAC rời (như PCM5102) hoặc sử dụng DAC nội bộ 8-bit của ESP32.

## 🛠 Yêu cầu phần cứng

1. **Board**: ESP32 (WROOM, DevKitV1...).
2. **Audio Output**: 
   - Module I2S DAC (Khuyên dùng: PCM5102) để có chất lượng âm thanh tốt nhất.
   - Hoặc loa/tai nghe kết nối trực tiếp vào chân DAC nội bộ (GPIO 25/26).
3. **LED**: Kết nối vào **GPIO 2**.
4. **Button**: Kết nối vào **GPIO 4** (Nhấn xuống GND).

## 📌 Sơ đồ chân (Mặc định)

| Linh kiện | Chân ESP32 | Ghi chú |
| :--- | :--- | :--- |
| **LED Status** | GPIO 2 | Có thể thay đổi trong `main.c` |
| **Button** | GPIO 4 | Nhấn giữ 5s để Reset Pairing |
| **I2S LRCK** | GPIO 25 | Cấu hình trong `menuconfig` |
| **I2S BCK** | GPIO 26 | Cấu hình trong `menuconfig` |
| **I2S DATA** | GPIO 22 | Cấu hình trong `menuconfig` |

## ⚙️ Cấu hình dự án

Sử dụng lệnh sau để mở bảng cấu hình:

```bash
idf.py menuconfig
```

- **Tên thiết bị**: `A2DP Example Configuration` -> `Local Bluetooth device name`.
- **Đầu ra âm thanh**: Chọn giữa "External I2S Codec" hoặc "Internal DAC".
- **Chân kết nối**: Cấu hình các chân I2S phù hợp với mạch của bạn.

## 📥 Cách biên dịch và nạp code

1. **Biên dịch**:
   ```bash
   idf.py build
   ```
2. **Nạp và theo dõi**:
   ```bash
   idf.py -p [PORT] flash monitor
   ```
   *(Thay `[PORT]` bằng cổng COM của bạn, ví dụ: `COM3` trên Windows hoặc `/dev/ttyUSB0` trên Linux).*

## 📖 Hướng dẫn sử dụng

1. **Ghép đôi lần đầu**: Sau khi nạp code, LED sẽ nhấp nháy. Tìm kiếm thiết bị Bluetooth có tên mặc định (ví dụ: `ESP_SPEAKER`) trên điện thoại và kết nối.
2. **Tự động kết nối**: Lần sau khi bạn bật nguồn ESP32, nó sẽ tự động kết nối lại với điện thoại của bạn trong khoảng 3-5 giây.
3. **Đổi thiết bị**: Để kết nối điện thoại khác, hãy nhấn giữ nút trên **GPIO 4** trong 5 giây cho đến khi thấy log thông báo "Button long press detected" và LED bắt đầu nhấp nháy lại.

## ⚠️ Lưu ý
- Nếu âm thanh bị giật, hãy kiểm tra lại nguồn điện cấp cho ESP32 và module DAC.
- Dự án hiện hỗ trợ codec **SBC** chuẩn của Bluetooth A2DP.
