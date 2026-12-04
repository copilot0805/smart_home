# ESP8266: cầu nối giữa STM32 và server của app

STM32 quyết định mọi thứ (khoá, đèn, mã cửa). ESP chỉ chuyển tin.
Giai đoạn này ESP **đẩy số đo, trạng thái, sự kiện lên server** và **chỉ in** lệnh app gửi xuống, chưa thi hành.

## Nạp

1. VS Code (có PlatformIO) > Open Folder > `smart_home/esp`.
2. Chép `include/secrets.example.h` thành `include/secrets.h` rồi điền 4 dòng. Nhóm đưa luôn file này lên Git (dự án demo). Repo đang Public nên chỉ dùng Wi-Fi/mật khẩu dành riêng cho demo.
3. Cắm USB vào cổng của khối ESP (đi qua chip CH340). Gạt **SW2 cả hai ON**.
4. Bấm Upload. Nếu báo không kết nối được, giữ nút reset STM32 trong lúc nạp.
5. Nạp xong gạt **SW2 cả hai OFF**, bấm reset STM32.

## Xem log

Gạt **SW2 số 1 ON, số 2 OFF** (STM32 vẫn gửi được xuống ESP), mở Serial Monitor.
Monitor chỉ hiện những gì ESP gửi ra.

| Dòng | Nghĩa |
|---|---|
| `# dang noi Wi-Fi ... (trang thai n)` | chưa vào được Wi-Fi. n = 1: không thấy mạng, n = 6: sai mật khẩu |
| `# da noi server, IP ...` | gọi server được |
| `NET:1` / `NET:0` | LCD hiện `Wi-Fi: OK` / `Wi-Fi: --` (OK = tới được server) |
| `# GET ... loi <mã>` | server không trả lời (mã âm) hoặc từ chối (mã 4xx, 5xx) |
| `ACK:<n>` | sự kiện số n đã lên server |
| `# LENH TU APP ...` | JSON lệnh app gửi xuống |

Server miễn phí trên Render ngủ khi không ai gọi, lần đầu có thể chờ gần một phút.

## Giao thức với STM32

Xem `firmware/Core/Inc/link_esp.h`.

## Giới hạn

- Không kiểm tra chứng chỉ của server (`setInsecure`), chỉ chấp nhận cho demo.
- Chưa thi hành và chưa xác nhận (ack) lệnh từ app: cần biết định dạng JSON của lệnh trước.
