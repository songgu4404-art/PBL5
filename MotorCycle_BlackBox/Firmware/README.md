# Firmware hộp đen ESP32-S3

## Cấu hình phần cứng

Đối chiếu dây với các số GPIO trong [`include/config.h`](include/config.h).

| Thiết bị | GPIO mặc định |
|---|---|
| IMU MPU6050/MPU6515 (I²C) | SDA 16, SCL 17 |
| microSD (SPI) | CS 39, SCK 40, MISO 42, MOSI 41 |
| LED rời | Xanh 5, đỏ 4, vàng 6 |
| Nút | 7, kéo lên nội, bấm nối GND |
| Modem | GPIO10 (TX ESP32) nối RX modem, GPIO11 (RX ESP32) nối TX modem |

ESP32-S3, IMU và module microSD cần chung GND và mức tín hiệu 3,3 V. Cấp nguồn cho từng module theo thông số của module. Firmware dò IMU ở địa chỉ I²C `0x68` (AD0 mức thấp) và `0x69` (AD0 mức cao). Giá trị `WHO_AM_I=0x68` chọn cấu hình MPU6050, còn `0x74` chọn cấu hình tương thích MPU6515. Cả hai dùng thang ±8 g và ±500 °/s. Khi thử thẻ, dùng thẻ đã định dạng FAT32. SPI microSD mặc định chạy ở 10 MHz, chỉnh được qua `SD_SPI_HZ`.

Ba LED trong bảng là LED rời. Mặc định chúng sáng ở mức HIGH. Đặt `LED_ACTIVE_LOW=1` nếu mạch LED sáng ở mức LOW. Còi mặc định tắt (`BUZZER_PIN=-1`) và dùng mức HIGH để bật nếu được gán chân. `SMS_NUMBER` để trống sẽ tắt gửi SMS.

- **GPS rời** — đặt `GPS_RX_PIN` theo mạch, giữ `GPS_ON_MODEM=0`. GPS cần xuất bản tin NMEA RMC có checksum. Mặc định baud 9600.
- **GNSS trên modem** — đặt `GPS_ON_MODEM=1` khi biến thể modem hỗ trợ `AT+QGPS` và `AT+QGPSLOC=2`. TaskSIM sở hữu UART AT và thăm dò GNSS mỗi giây khi UART rảnh. Gửi SMS có thể làm trễ thăm dò GNSS. Dùng GPS UART riêng nếu cần cập nhật 1 Hz cả lúc gửi SMS.
- IMU và microSD phải sẵn sàng để bắt đầu ghi. TaskSD tạo CSV khi hàng đợi đã có bản ghi đầu tiên. Nếu đã cấu hình GPS, firmware chờ fix tối đa 15 giây kể từ lúc bắt đầu vòng kiểm tra khởi động. Modem được khởi tạo riêng khi cần SMS hoặc GNSS. Trong khi chạy, vị trí GPS được xem là mới trong tối đa 4 giây.
- Khi chưa đồng bộ giờ GPS, log ghi `utc_epoch=0` và SMS ghi `chua dong bo`. Sau khi nhận giờ hợp lệ, phần mềm tiếp tục tính giờ từ đồng hồ đơn điệu khi mất fix. SMS hiển thị giờ Việt Nam.

Từ thư mục gốc dự án:

```powershell
pio run -d Firmware
```

`platformio.ini` cấu hình flash 16 MB và PSRAM octal. Đối chiếu biến thể in trên module ESP32-S3 trước khi nạp. Để tìm cổng và đọc log khi cấp nguồn, dùng `pio device list` rồi chạy `pio device monitor -b 115200 -p COMx` với cổng USB của board.

PlatformIO gọi `model/build/model_build.py` để biên dịch gói C++ trong `model/generated/`. Khi đổi mô hình, dùng công cụ xuất trong `model/tools/`. TaskAI truyền cửa sổ IMU 6 trục vào `fall_model::predict(window)` và nhận kết quả ngã hoặc không ngã. Gói mô hình thực hiện toàn bộ tiền xử lý, trích đặc trưng và suy luận. [Quy trình xuất gói RF100](model/README.md)

[Lưu đồ tổng và lưu đồ từng tác vụ dạng PDF](../Doc/README.md)

## Lịch và cơ chế đồng bộ

| Task | Nhịp | Đồng bộ |
|---|---|---|
| IMU | Timer 1.000 µs, core 1, ưu tiên 6 | Thông báo tác vụ đánh thức IMU. Khóa quay chỉ giữ khi truy cập một ô đệm vòng. Gửi bản ghi vào hàng đợi với thời gian chờ bằng 0. |
| Control | 20 ms, core 0, ưu tiên 5 | Binary semaphore từ ngắt nút. Chống dội GPIO. Mutex cho bản ghi GPS và queue cho yêu cầu/kết quả AI, SMS. |
| GPS | UART rời cập nhật tối đa mỗi giây | Mutex có priority inheritance bảo vệ fix hiện tại và fix hợp lệ cuối. |
| SD | Queue nhận mẫu và mốc, flush theo khối | TaskSD sở hữu giao diện thẻ. |
| SIM | Queue SMS, core 0, ưu tiên 2 | TaskSIM sở hữu UART modem. Giữ thứ tự cảnh báo rồi cập nhật và báo kết quả cho Control. |
| AI | Cửa sổ mới mỗi 500 mẫu khi nhánh AI hoạt động và tác vụ AI đang rảnh | Sao chép có kiểm tra số thứ tự vào bộ đệm riêng. Kết quả cũ qua ranh giới sự cố bị bỏ theo thế hệ của yêu cầu. |

Các mốc ban đầu là đứng yên 3 giây, nghiêng trên 65° trong 4 giây, cả hai góc dưới 30° trong 7 giây. Cảnh báo chờ phản hồi 120 giây và cho phép xác nhận muộn 120 giây sau khi phục hồi. Firmware giữ hai loại sự cố và dùng chung quy trình SMS.

## Kiểm tra khi cấp nguồn

### Kết quả trên board ngày 08/12/2026

ESP32-S3 đã giao tiếp với EG800K ở 115200 baud qua GPIO10 (TX ESP32 → RX modem) và GPIO11 (RX ESP32 ← TX modem). Với `GPS_ON_MODEM=1`, Serial đã báo `Modem: AT/SMS ready` và `GNSS: valid position`. Trong phiên ghi `/log_00020.csv`, GPS từng mất vị trí rồi bắt lại. Bộ đếm đạt `written=24878`, với `imu_read_err=0`, `log_drop=0` và `sd_err=0`.

Khi có cảnh báo ngã, firmware bật LED đỏ và đưa SMS vào hàng đợi gửi đến `SMS_NUMBER`. Khi GPS có vị trí mới, tin chứa link Google Maps của vị trí đó. Để kiểm tra đầu cuối, chờ `GNSS: valid position`, bấm nút GPIO7 một lần rồi mở link trong tin trên điện thoại nhận. Việc nhận SMS trên điện thoại chưa được xác nhận trong lần kiểm tra này.

### Ý nghĩa đèn và log

| Hiện tượng | Kiểm tra trên Serial Monitor |
|---|---|
| Xanh nháy | Đang khởi tạo hoặc chờ GPS nếu đã cấu hình. |
| Đỏ nháy hai lần mỗi giây | Lỗi khởi động. Xem dòng `IMU:`, `SD:` hoặc `BOOT:` phía trên. `SD: mount failed` báo lỗi gắn thẻ, còn `SD: cannot open or write header` báo lỗi tạo tệp CSV hoặc ghi tiêu đề. |
| Vàng sáng | Dung lượng trống đo được còn khoảng 8 MB hoặc ít hơn. Lỗi ghi được báo riêng qua `SD: short write` và `sd_err`. |
| Xanh sáng sau khởi động | Tìm `IMU: sample read OK`, `SD: logging to /log_00001.csv` (số tệp có thể khác) và `RUN: IMU logging started`. Đọc hai dòng thống kê cách nhau 5 giây để kiểm tra `written` tăng. |
| Đỏ sáng liên tục sau khởi động | Đang có cảnh báo ngã, kể cả cảnh báo thủ công do bấm nút. |

`imu_read_err` đếm lỗi đọc I²C khi đang lấy mẫu. `imu_miss` còn tính các mẫu trễ. `log_drop` đếm bản ghi bị bỏ và `sd_err` đếm lỗi thẻ. Sau khi chạy thử, kiểm tra tệp CSV có các dòng `ax,ay,az,gx,gy,gz` thay đổi khi đổi hướng MPU6050. Khi xác nhận trên phần cứng, theo dõi các chỉ số lúc chạy AI, ghi thẻ và gửi SMS đồng thời. Kiểm tra thêm mất GPS, bấm nút khi xe còn nghiêng, dựng xe rồi bấm nút, và hết 2 phút chưa phản hồi. Ngưỡng nhận biết chuyển động và góc cần hiệu chỉnh theo hướng lắp thực tế.
