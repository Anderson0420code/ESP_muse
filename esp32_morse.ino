// ESP32 摩斯電碼派工機 — 7-bit dit-dah 編碼
// 給 Li：按鈕在 GPIO 21，短按 = dit (0)，長按 = dah (1)
// 敲滿 7 下 = 一個 ASCII 字元（編碼就是 ASCII 編號的二進位）
// 控制碼：4=送出 8=刪除上一字元 10=換行 24=全部清除 27=取消
//
// 燒錄前要改的只有下面四行（WiFi 和寄信帳號，只留在你的板子上）
// 寄信需要 Arduino IDE 先安裝函式庫：ESP Mail Client（作者 mobizt）
// Gmail 寄信要用「應用程式密碼」，不是你的登入密碼

#include <WiFi.h>
#include <ESP_Mail_Client.h>

#define WIFI_SSID   "改成你家的WiFi名稱"
#define WIFI_PASS   "改成你家的WiFi密碼"
#define SMTP_USER   "你的信箱@gmail.com"      // 用你驗證過的那個信箱寄
#define SMTP_PASS   "你的應用程式密碼"          // 16 碼應用程式密碼
#define MAIL_TO     "your-ai@example.com"

#define BUTTON_PIN  21
#define LED_PIN     2
// 按鈕模組按下時輸出 HIGH 就設 true，輸出 LOW 就設 false
// 如果燒完發現沒按就一直觸發，把這行改成 false
#define BUTTON_ACTIVE_HIGH true

#define DIT_DAH_MS  250   // 按住超過 250ms 算 dah，短於算 dit
#define DEBOUNCE_MS 30

String message = "";
uint8_t bits = 0;
int bitCount = 0;
bool lastState = false;
unsigned long pressStart = 0;
unsigned long lastChange = 0;

SMTPSession smtp;

void blinkLed(int times, int ms) {
  for (int i = 0; i < times; i++) {
    digitalWrite(LED_PIN, HIGH);
    delay(ms);
    digitalWrite(LED_PIN, LOW);
    delay(ms);
  }
}

bool sendMail(const String &body) {
  Session_Config config;
  config.server.host_name = "smtp.gmail.com";
  config.server.port = 465;
  config.login.email = SMTP_USER;
  config.login.password = SMTP_PASS;
  config.login.user_domain = "";

  SMTP_Message msg;
  msg.sender.name = "Li ESP32";
  msg.sender.email = SMTP_USER;
  msg.subject = "ESP32 Morse dispatch";
  msg.addRecipient("Llama.CMuse", MAIL_TO);
  msg.text.content = body.c_str();
  msg.text.charSet = "utf-8";

  if (!smtp.connect(&config)) return false;
  bool ok = MailClient.sendMail(&smtp, &msg);
  smtp.closeSession();
  return ok;
}

void handleChar(uint8_t c) {
  switch (c) {
    case 4:   // EOT 送出
      Serial.println("\n[SEND] " + message);
      if (message.length() == 0) { blinkLed(5, 80); break; }
      if (sendMail(message)) {
        Serial.println("[OK] mail sent");
        digitalWrite(LED_PIN, HIGH); delay(1000); digitalWrite(LED_PIN, LOW);
        message = "";
      } else {
        Serial.println("[FAIL] mail not sent, message kept");
        blinkLed(5, 80);
      }
      break;
    case 8:   // BS 刪除上一字元
      if (message.length() > 0) message.remove(message.length() - 1);
      Serial.println("\n[BS] " + message);
      blinkLed(1, 60);
      break;
    case 10:  // LF 換行
      message += '\n';
      Serial.println("\n[LF]");
      break;
    case 24:  // CAN 全部清除
      message = "";
      Serial.println("\n[CLEAR]");
      blinkLed(3, 60);
      break;
    case 27:  // ESC 取消
      message = "";
      Serial.println("\n[CANCEL]");
      blinkLed(2, 200);
      break;
    default:
      if (c >= 32 && c < 127) {
        message += (char)c;
        Serial.print((char)c);
        blinkLed(1, 40);  // 解出一個字元閃一下
      } else {
        Serial.printf("\n[?] unknown code %d\n", c);
        blinkLed(5, 80);
      }
      break;
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(BUTTON_PIN, INPUT);
  pinMode(LED_PIN, OUTPUT);

  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("WiFi connecting");
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  Serial.println("\nWiFi OK: " + WiFi.localIP().toString());
  Serial.println("Ready. Short press = dit, long press = dah, 7 presses = 1 char.");
  blinkLed(2, 150);
}

void loop() {
  bool raw = digitalRead(BUTTON_PIN) == HIGH;
  bool pressed = BUTTON_ACTIVE_HIGH ? raw : !raw;
  unsigned long now = millis();

  if (pressed != lastState && now - lastChange > DEBOUNCE_MS) {
    lastChange = now;
    lastState = pressed;
    if (pressed) {
      pressStart = now;
      digitalWrite(LED_PIN, HIGH);  // 按著的時候 LED 亮，給你手感回饋
    } else {
      digitalWrite(LED_PIN, LOW);
      unsigned long held = now - pressStart;
      int bit = (held >= DIT_DAH_MS) ? 1 : 0;
      bits = (bits << 1) | bit;
      bitCount++;
      Serial.print(bit ? "-" : ".");
      if (bitCount == 7) {
        handleChar(bits);
        bits = 0;
        bitCount = 0;
      }
    }
  }
}
