# Mô hình RF100 cho ESP32

| Thư mục | Chức năng |
| --- | --- |
| `tools/` | `export_model.py` chuyển `rf100_raw_imu.joblib` sang C++. `check_model.py` đối chiếu đặc trưng và nhãn dự đoán giữa Python và C++. |
| `templates/` | Mẫu mã C++ dùng khi xuất mô hình. |
| `generated/` | Ba tệp C++ được sinh khi xuất mô hình và dùng để biên dịch firmware gồm `fall_model.cpp`, `fall_model.h` và `rf100_parameters.h`. |
| `build/` | `model_build.py` thêm đường dẫn tiêu đề và đăng ký tệp C++ với PlatformIO qua `extra_scripts`. |

## Xuất và kiểm tra mô hình

Từ thư mục gốc kho mã, dùng môi trường Python của ModelAI để đọc tệp đã huấn luyện. Sửa đường dẫn `$model` khi dùng phiên khác.

```powershell
$python = '.\ModelAI\MotorcycleFallRF100\.venv\Scripts\python.exe'
$model = 'ModelAI/MotorcycleFallRF100/results/RUN_20261118_003607_774403/deployment/rf100_raw_imu.joblib'
& $python Firmware/model/tools/export_model.py $model
& $python Firmware/model/tools/check_model.py $model
```

Lệnh xuất cập nhật `generated/`. Chạy kiểm tra với cùng tệp `.joblib` đã dùng để xuất. Lệnh kiểm tra dùng GCC mặc định hoặc `--cxx cl` trong môi trường dòng lệnh của Visual Studio. Xem [cách biên dịch firmware](../README.md) sau khi xuất.

Firmware gọi `fall_model::predict(window)` với 2.000 mẫu MPU6050 thô,
6 trục, 1 kHz, thang ±8 g và ±500 °/s. Gói C++ đổi đơn vị, bù độ lệch con quay,
lọc, hạ tần, tính 24 đặc trưng và suy luận Random Forest.
