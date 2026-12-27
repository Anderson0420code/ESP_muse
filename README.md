# ESP_muse

ESP32 摩斯電碼輸入裝置。透過按鈕敲擊或藍牙鍵盤輸入文字，
經 Wi-Fi 以電子郵件寄送至指定信箱，適用於向 AI 助理派送任務等情境。

## 編碼方式：7-bit dit-dah

每個字元固定輸入 7 次：短按為 dit (0)，長按為 dah (1)，
編碼值即該字元 ASCII 編號之二進位表示，128 種組合涵蓋全部 ASCII 字元，
無需分隔符號。

範例：`H` = 72 = `1001000` = dah-dit-dit-dah-dit-dit-dit。
完整編碼表見 [encoding_table.md](encoding_table.md)。

控制碼定義如下（使用 ASCII 控制碼區）：

| 功能 | ASCII | 編碼 |
|---|---|---|
| 送出 | 4 (EOT) | `·····−·` |
| 刪除上一字元 | 8 (BS) | `····−··` |
| 換行 | 10 (LF) | `····−·−` |
| 全部清除 | 24 (CAN) | `·−·−···` |
| 取消 | 27 (ESC) | `·−·−·−−` |

## 硬體接線

按鈕模組：蒲洋國際電子 1427

| ESP32 | 1427 按鈕模組 |
|---|---|
| VIN | VCC |
| GND | GND |
| GPIO 21 | OUT |

狀態指示使用板載 LED（GPIO 2）：按壓時亮起、解碼完成閃爍一次、
寄送成功長亮 1 秒、寄送失敗快閃 5 次。

## 程式版本

- `esp32_morse.ino`：按鈕輸入版
- `esp32_morse_keyboard.ino`：按鈕與藍牙鍵盤（BLE HID）雙輸入版，
  兩者共用同一訊息緩衝。鍵盤 Enter 送出、Esc 取消、Backspace 刪除

## 安裝與設定

1. 於 Arduino IDE 安裝函式庫：
   - **ESP Mail Client**（作者 mobizt）：兩版本皆需
   - **NimBLE-Arduino**（作者 h2zero）：僅雙輸入版需
2. 修改程式開頭之設定：Wi-Fi 名稱與密碼、寄件信箱、
   應用程式密碼、收件信箱。Gmail 須使用 16 碼應用程式密碼。
3. 工具 → Partition Scheme → **Huge APP (3MB No OTA)**。
   預設分割區（1.25MB）容量不足。
4. 上傳程式，開啟 Serial Monitor（115200）確認 Wi-Fi 與藍牙連線狀態。

## 已知問題與處理

- NimBLE 新版 `getDevice()` 回傳 const 指標，宣告須加 `const`。
- 藍牙回呼執行於小堆疊任務，於回呼內寄信或延遲將導致 stack overflow。
  本程式採佇列設計：回呼僅將字元入列，主迴圈負責處理。
- 按鈕接線不良將造成輸入浮動，Serial 持續輸出異常符號時應檢查接線。

## License

MIT
