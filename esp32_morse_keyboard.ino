// ESP32 摩斯電碼派工機 v2 — 按鈕 (GPIO 21) + 藍牙鍵盤雙輸入
// 給 Li：摩斯敲帥的，鍵盤打長的，兩個共用同一個訊息緩衝和送出邏輯
//
// 鍵盤用法：
//   1. 把藍牙鍵盤切到配對模式，ESP32 會自動掃描 HID 裝置並連上
//   2. 打字直接進緩衝，Backspace 刪字，Enter 送出，Esc 取消
//   3. 第一次配對可能要在鍵盤上按確認；連上後 Serial 會印鍵盤名稱
//
// 需要的函式庫：ESP Mail Client（mobizt）、NimBLE-Arduino（h2zero）
// 燒錄前改下面四行（WiFi 和寄信帳號，只留在你的板子上）

#include <WiFi.h>
#include <ESP_Mail_Client.h>
#include <NimBLEDevice.h>

#define WIFI_SSID   "改成你家的WiFi名稱"
#define WIFI_PASS   "改成你家的WiFi密碼"
#define SMTP_USER   "你的信箱@gmail.com"
#define SMTP_PASS   "你的應用程式密碼"
#define MAIL_TO     "your-ai@example.com"

#define BUTTON_PIN  21
#define LED_PIN     2
#define BUTTON_ACTIVE_HIGH true
#define DIT_DAH_MS  250
#define DEBOUNCE_MS 30

String message = "";
uint8_t bits = 0;
int bitCount = 0;
bool lastState = false;
unsigned long pressStart = 0;
unsigned long lastChange = 0;

SMTPSession smtp;
NimBLEClient *bleClient = nullptr;
bool keyboardConnected = false;

void blinkLed(int times, int ms) {
  for (int i = 0; i < times; i++) {
    digitalWrite(LED_PIN, HIGH); delay(ms);
    digitalWrite(LED_PIN, LOW);  delay(ms);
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
  msg.subject = "ESP32 dispatch";
  msg.addRecipient("Llama.CMuse", MAIL_TO);
  msg.text.content = body.c_str();
  msg.text.charSet = "utf-8";

  if (!smtp.connect(&config)) return false;
  bool ok = MailClient.sendMail(&smtp, &msg);
  smtp.closeSession();
  return ok;
}

// 摩斯控制碼和鍵盤共用這個入口：c 是 ASCII 或控制碼
void handleChar(uint8_t c) {
  switch (c) {
    case 4:   // EOT / 鍵盤 Enter 送出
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
      }
      break;
  }
}

// ---------- 藍牙鍵盤 (BLE HID host) ----------

// USB HID keycode -> ASCII（只處理常用鍵，shift 由 modifier 決定）
char keycodeToAscii(uint8_t code, bool shift) {
  if (code >= 0x04 && code <= 0x1D) {           // a-z
    char c = 'a' + (code - 0x04);
    return shift ? toupper(c) : c;
  }
  if (code >= 0x1E && code <= 0x26) {           // 1-9
    const char *sym = "!@#$%^&*(";
    return shift ? sym[code - 0x1E] : ('1' + (code - 0x1E));
  }
  switch (code) {
    case 0x27: return shift ? ')' : '0';
    case 0x2C: return ' ';
    case 0x2D: return shift ? '_' : '-';
    case 0x2E: return shift ? '+' : '=';
    case 0x2F: return shift ? '{' : '[';
    case 0x30: return shift ? '}' : ']';
    case 0x31: return shift ? '|' : '\\';
    case 0x33: return shift ? ':' : ';';
    case 0x34: return shift ? '"' : '\'';
    case 0x35: return shift ? '~' : '`';
    case 0x36: return shift ? '<' : ',';
    case 0x37: return shift ? '>' : '.';
    case 0x38: return shift ? '?' : '/';
    default:   return 0;
  }
}

uint8_t prevKeys[6] = {0};

// BLE 回呼跑在 NimBLE 任務裡，堆疊很小，不能在裡面寄信或 delay。
// 回呼只把字元丟進佇列，loop() 再慢慢處理。
#define QUEUE_SIZE 64
volatile uint8_t charQueue[QUEUE_SIZE];
volatile int queueHead = 0;
volatile int queueTail = 0;

void enqueueChar(uint8_t c) {
  int next = (queueHead + 1) % QUEUE_SIZE;
  if (next != queueTail) {
    charQueue[queueHead] = c;
    queueHead = next;
  }
}

void onKeyboardReport(NimBLERemoteCharacteristic *chr, uint8_t *data, size_t len, bool isNotify) {
  if (len < 8) return;
  bool shift = (data[0] & 0x22) != 0;  // 左/右 Shift
  for (int i = 2; i < 8; i++) {
    uint8_t code = data[i];
    if (code == 0) continue;
    bool already = false;
    for (int j = 0; j < 6; j++) if (prevKeys[j] == code) already = true;
    if (already) continue;  // 只處理新按下的鍵
    if (code == 0x28) enqueueChar(4);        // Enter = 送出
    else if (code == 0x29) enqueueChar(27);  // Esc = 取消
    else if (code == 0x2A) enqueueChar(8);   // Backspace
    else {
      char c = keycodeToAscii(code, shift);
      if (c) enqueueChar((uint8_t)c);
    }
  }
  memcpy(prevKeys, data + 2, 6);
}

class ClientCallbacks : public NimBLEClientCallbacks {
  void onConnect(NimBLEClient *c) { keyboardConnected = true; }
  void onDisconnect(NimBLEClient *c) {
    keyboardConnected = false;
    Serial.println("\n[BLE] keyboard disconnected, rescanning...");
  }
};

bool connectKeyboard(const NimBLEAdvertisedDevice *dev) {
  bleClient = NimBLEDevice::createClient();
  bleClient->setClientCallbacks(new ClientCallbacks(), true);
  if (!bleClient->connect(dev)) return false;
  // HID service 0x1812，report characteristic 0x2A4D
  NimBLERemoteService *svc = bleClient->getService(NimBLEUUID((uint16_t)0x1812));
  if (!svc) return false;
  bool subscribed = false;
  auto chars = svc->getCharacteristics(true);
  for (auto *chr : chars) {
    if (chr->getUUID().equals(NimBLEUUID((uint16_t)0x2A4D)) && chr->canNotify()) {
      if (chr->subscribe(true, onKeyboardReport)) subscribed = true;
    }
  }
  return subscribed;
}

void scanForKeyboard() {
  NimBLEScan *scan = NimBLEDevice::getScan();
  scan->setActiveScan(true);
  NimBLEScanResults results = scan->getResults(5 * 1000, false);
  for (int i = 0; i < results.getCount(); i++) {
    const NimBLEAdvertisedDevice *dev = results.getDevice(i);
    if (dev->isAdvertisingService(NimBLEUUID((uint16_t)0x1812))) {
      Serial.printf("[BLE] found HID device: %s\n", dev->getName().c_str());
      if (connectKeyboard(dev)) {
        Serial.println("[BLE] keyboard connected");
        blinkLed(3, 120);
        return;
      }
    }
  }
  Serial.println("[BLE] no keyboard found, put it in pairing mode");
}

// ---------- 主程式 ----------

void setup() {
  Serial.begin(115200);
  pinMode(BUTTON_PIN, INPUT);
  pinMode(LED_PIN, OUTPUT);

  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.print("WiFi connecting");
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  Serial.println("\nWiFi OK: " + WiFi.localIP().toString());

  NimBLEDevice::init("Arcs-Morse");
  NimBLEDevice::setSecurityAuth(true, true, true);  // bonding + MITM + secure connections
  scanForKeyboard();

  Serial.println("Ready. Morse button on GPIO 21, or type on the Bluetooth keyboard.");
  blinkLed(2, 150);
}

unsigned long lastScan = 0;

void loop() {
  // 處理藍牙鍵盤佇列（寄信、delay 都在這裡做，堆疊夠大）
  while (queueTail != queueHead) {
    uint8_t c = charQueue[queueTail];
    queueTail = (queueTail + 1) % QUEUE_SIZE;
    handleChar(c);
  }

  // 鍵盤斷線就每 10 秒重掃一次（摩斯輸入不受影響）
  if (!keyboardConnected && millis() - lastScan > 10000) {
    lastScan = millis();
    scanForKeyboard();
  }

  bool raw = digitalRead(BUTTON_PIN) == HIGH;
  bool pressed = BUTTON_ACTIVE_HIGH ? raw : !raw;
  unsigned long now = millis();

  if (pressed != lastState && now - lastChange > DEBOUNCE_MS) {
    lastChange = now;
    lastState = pressed;
    if (pressed) {
      pressStart = now;
      digitalWrite(LED_PIN, HIGH);
    } else {
      digitalWrite(LED_PIN, LOW);
      int bit = (now - pressStart >= DIT_DAH_MS) ? 1 : 0;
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
