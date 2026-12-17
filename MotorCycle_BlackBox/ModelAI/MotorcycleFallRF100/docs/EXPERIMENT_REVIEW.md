# Đối chiếu dữ liệu và phạm vi đánh giá RF100

## Nguồn dữ liệu

Đã đối chiếu 10 bản ghi trong `data/original/` với SHA-256 trong manifest của
ModelAI và từng tệp đầu vào của MATLAB. Cả 10 bản đều khớp từng byte.
Khi chuẩn hóa xuống dòng CRLF/LF để so sánh, nội dung cũng khớp với cả hai
ZIP có sẵn trong [Data](../../../Data/) và các CSV cùng tên trong thư mục đó. Hai ZIP được đối chiếu tại
chỗ. Nguồn tải của ZIP chưa được xác thực bằng bản tải mới từ nhà xuất bản.


## Chia tập và chọn mô hình

- RF100 chia theo bản ghi cha. TRAIN, VALIDATION và TEST có lần lượt 6, 2 và 2 bản ghi thực. Bộ nạp manifest đọc được 600, 200 và 200 biến thể tương ứng. Khi huấn luyện, chỉ biến thể TRAIN được dùng để fit. Biến thể VALIDATION và TEST dùng để đánh giá độ nhạy sau khi khóa mô hình.
- Bias gyro của AI được ước lượng từ TRAIN. Pipeline chọn mô hình và ngưỡng bằng hai bản ghi VALIDATION thực rồi mới đánh giá TEST. Hai bản ghi TEST thực cũng nằm ngoài nhóm MATLAB BUILD.
- MATLAB và AI dùng hai cách chia khác nhau. `fall_roundabout` thuộc AI VALIDATION nhưng nằm trong MATLAB BUILD. Bước hiệu chỉnh lại thành phần gia tốc do vị trí lắp sử dụng bias của AI TRAIN, trong khi bộ sinh ban đầu vẫn được hiệu chỉnh bằng nhóm MATLAB BUILD. Đây là giới hạn của tính độc lập ở VALIDATION đối với mô hình huấn luyện bằng dữ liệu tăng cường. Một thí nghiệm tách tập nghiêm ngặt cần dùng cùng cách chia cha và hiệu chỉnh bộ sinh chỉ từ AI TRAIN trước khi sinh lại dữ liệu.

## Diễn giải kết quả

Phiên lưu `RUN_20261118_003607_774403` có 333 cửa sổ TEST có nhãn, trong đó
có 4 cửa sổ dương tính từ **một sự kiện ngã độc lập**. Các cửa sổ chồng lấn
và các biến thể cùng cha tương quan với nhau. Khi báo cáo kết quả, ghi cả
số cửa sổ lẫn số bản ghi hoặc sự kiện độc lập. Chỉ số gộp gồm TRAIN là số liệu
chẩn đoán trên dữ liệu đã dùng để fit.

Pipeline thí nghiệm lọc liên tục theo bản ghi. Gói nhúng khởi tạo bộ lọc
theo từng cửa sổ IMU thô. Hai triển khai Python và C++ của hợp đồng nhúng
đã cho cùng nhãn trên 1.979 cửa sổ đối chiếu. Trong phép so sánh theo cùng
cửa sổ, lọc liên tục và lọc riêng từng cửa sổ có 2 nhãn khác nhau. Độ trễ
0,359 giây trong báo cáo đến từ pipeline trên máy tính. Đánh giá thiết bị
cần đo riêng thời gian lấy mẫu, dự đoán, kích hoạt cảnh báo và gửi SMS
trên hệ thống tích hợp.
