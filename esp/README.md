# ESP8266: cầu nối giữa STM32 và server của app

STM32 quyết định mọi thứ (khoá, đèn, mã cửa, cảnh báo cháy/gas). ESP8266 chuyển tin hai chiều:
- Đẩy số đo (`ENV`), trạng thái (`STATE`), sự kiện (`EVT`) lên `POST /api/iot/telemetry`
- Poll lệnh (`GET /api/iot/commands`), chuyển `CMD:<id>,...` xuống STM32, chờ `RES:<id>,OK|ERR|BUSY` và xác nhận `POST /api/iot/commands/ack`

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
| `# gui STM32: CMD:...` | lệnh app đã được chuyển xuống STM32 |
| `# STM32 RES <id> -> <status>` | kết quả STM32 trả về (`OK` / `ERR` / `BUSY`), ESP sẽ gửi `/api/iot/commands/ack` |

Server miễn phí trên Render ngủ khi không ai gọi, lần đầu có thể chờ gần một phút.

## Đồng bộ mã cửa với app

- **Đổi trên kit** (menu → Đổi mã): ESP đăng nhập bằng `APP_USER`/`APP_PASS` trong `secrets.h` rồi gọi `POST /api/lock/change-pin`. Chưa điền 2 dòng này thì LCD báo `ESP chua co tai khoan app`.
- Hai bên đang khác mã: đổi mã trên kit một lần là app nhận theo. Còn khi đổi trên app, ô "mã hiện tại" phải nhập mã đang dùng trên kit.
- Server phải chạy bản app từ commit `9a1bdcd` trở đi (trong `/docs` có `/api/alerts/unmute`). Bản cũ hơn sẽ hoàn tác mã vừa đổi trên kit.
- **Đổi trên app**: kit chỉ đổi theo khi server đẩy xuống hàng lệnh `uartLine` = `CMD:<id>,SETPIN,<cũ>,<mới>` (`<id>` tối đa 40 ký tự).
- Lệnh nằm sẵn trên server lúc ESP vừa kết nối (lại) bị bỏ và trả `TIMEOUT`.
- Server chỉ chờ kit trả lời 6 giây. Nếu mạng chậm quá, app báo lỗi dù kit đã đổi mã; ESP tự gửi mã mới lên lại (cần `APP_USER`/`APP_PASS`).

## Mức gas/khói gửi lên app

Server báo động ngay khi thấy mức ≥ 200, còn STM32 đợi giữ đủ 5 giây (gas) hoặc 10 giây (khói). Trong lúc đợi ESP gửi tối đa 199, nên app chỉ hiện cảnh báo và không bị kẹt ở báo động giả.

## Giao thức với STM32

Xem `firmware/Core/Inc/link_esp.h`.

## Giới hạn

- Không kiểm tra chứng chỉ của server (`setInsecure`), chỉ chấp nhận cho demo.
- Mặc định trỏ tài khoản sạch `user1` (`DEVICE_TOKEN = "sh_user1_hw_token"` trong `include/secrets.h`).
