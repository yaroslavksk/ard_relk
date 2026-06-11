#include <SPI.h>
#include <Ethernet.h>
#include <SD.h>

// ==================== ПИНЫ ====================
const int VOLTAGE_1_PIN = A0;
const int VOLTAGE_2_PIN = A1;
const int BUTTON_PIN = 3;
const int RELAY_1 = 2;
const int RELAY_2 = 5;
const int SD_CS_PIN = 4;
const int ETH_CS_PIN = 10;

// ==================== НАСТРОЙКИ ====================
const float VOLTAGE_MIN = 10.0;
const float VOLTAGE_MAX = 392.0;
const float CALIBRATION = 0.752;
const int SAMPLES = 5;

enum Mode { AUTO_MODE, MANUAL_MODE };
Mode currentMode = AUTO_MODE;
enum Source { LINE1, LINE2, NONE };
Source currentSource = NONE;

unsigned long manualModeStartTime = 0;
const unsigned long AUTO_RETURN_MS = 10000;

float lastVoltage1 = 0, lastVoltage2 = 0;
bool line1OK = false, line2OK = false;

byte mac[] = { 0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xED };
IPAddress fallbackIP(192,168,1,200);
EthernetServer server(80);

// ==================== ПРОТОТИПЫ ====================
float readVoltage(int pin);
void checkLines();
void switchToLine(Source line);
void handleButton();
void writeLog(const char* msg);
void writeLog(String msg);
String getTimestamp();
void handleWebClient();
void sendHtmlPage(EthernetClient &client);
void sendJsonStatus(EthernetClient &client);
void sendRedirect(EthernetClient &client);
void sendLogFile(EthernetClient &client);

// ==================== SETUP ====================
void setup() {
  pinMode(RELAY_1, OUTPUT);
  pinMode(RELAY_2, OUTPUT);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  digitalWrite(RELAY_1, HIGH);
  digitalWrite(RELAY_2, HIGH);
  
  Serial.begin(9600);
  Serial.println(F("AVR System starting..."));
  
  // --- Управление CS пинами (отключаем оба устройства) ---
  pinMode(SD_CS_PIN, OUTPUT);
  pinMode(ETH_CS_PIN, OUTPUT);
  digitalWrite(SD_CS_PIN, HIGH);   // SD отключена
  digitalWrite(ETH_CS_PIN, HIGH);  // Ethernet отключен (но библиотека сама управляет)
  
  // --- Инициализация Ethernet (первым) ---
  Serial.print(F("Ethernet DHCP... "));
  //if (Ethernet.begin(mac) == 0) {
  //  Serial.println(F("failed, using static IP"));
  //  Ethernet.begin(mac, fallbackIP);
 // } //по dhcp
 IPAddress ip(192, 168, 1, 200); // Адрес для Arduino
 IPAddress dns(192, 168, 1, 1);  // Адрес DNS-сервера (можно указать адрес роутера)
 IPAddress gateway(192, 168, 1, 1); // Адрес шлюза (тот же, что и DNS)
 IPAddress subnet(255, 255, 255, 0); // Маска подсети

Ethernet.begin(mac, ip, dns, gateway, subnet);
  Serial.print(F("IP: "));
  Serial.println(Ethernet.localIP());
  server.begin();
  
  // Небольшая задержка для стабилизации Ethernet
  delay(100);
  
  // --- Инициализация SD (после Ethernet) ---
  // Явно активируем SD, отключив Ethernet CS (библиотека Ethernet должна отпустить SPI)
  digitalWrite(ETH_CS_PIN, HIGH); // убеждаемся, что Ethernet не мешает
  delay(50);
  if (!SD.begin(SD_CS_PIN)) {
    Serial.println(F("SD card error - logging disabled"));
  } else {
    Serial.println(F("SD card OK"));
    writeLog("System started");
  }
  // После инициализации SD отключаем её CS, чтобы не мешать Ethernet
  digitalWrite(SD_CS_PIN, HIGH);
  
  currentSource = LINE1;
  Serial.println(F("Initial state: LINE1"));
}

// ==================== LOOP ====================
void loop() {
  handleButton();
  if (currentMode == AUTO_MODE) checkLines();
  
  if (currentMode == MANUAL_MODE && manualModeStartTime != 0) {
    if (millis() - manualModeStartTime > AUTO_RETURN_MS) {
      currentMode = AUTO_MODE;
      manualModeStartTime = 0;
      Serial.println(F("Auto mode (timeout)"));
      writeLog("Returned to AUTO mode");
    }
  }
  
  Ethernet.maintain();
  handleWebClient();
  static unsigned long lastDebug = 0;
  if (millis() - lastDebug > 5000) {
  Serial.print("DEBUG U1="); Serial.print(lastVoltage1);
  Serial.print(" U2="); Serial.println(lastVoltage2);
  lastDebug = millis();
}
  delay(100);
}

// ==================== ИЗМЕРЕНИЯ ====================
float readVoltage(int pin) {
  const int N = 11;  // нечётное количество для медианы
  float values[N];
  for (int i = 0; i < N; i++) {
    int raw = analogRead(pin);
    values[i] = abs((raw - 512) * CALIBRATION);
    delay(2);
  }
  // Сортировка пузырьком для медианы (можно заменить на быструю, но для N=11 OK)
  for (int i = 0; i < N-1; i++) {
    for (int j = i+1; j < N; j++) {
      if (values[i] > values[j]) {
        float t = values[i];
        values[i] = values[j];
        values[j] = t;
      }
    }
  }
  return values[N/2]; // медиана
}

// ==================== АВТОМАТИКА ====================
void checkLines() {
  static unsigned long lastCheck = 0;
  if (millis() - lastCheck < 1000) return;
  
  lastVoltage1 = readVoltage(VOLTAGE_1_PIN);
  lastVoltage2 = readVoltage(VOLTAGE_2_PIN);
  
  bool prev1 = line1OK, prev2 = line2OK;
  line1OK = (lastVoltage1 >= VOLTAGE_MIN && lastVoltage1 <= VOLTAGE_MAX);
  line2OK = (lastVoltage2 >= VOLTAGE_MIN && lastVoltage2 <= VOLTAGE_MAX);
  
if (prev1 != line1OK) {
  char buf[60];
  char v_str[10];
  dtostrf(lastVoltage1, 5, 1, v_str); // 5 символов, 1 знак после запятой
  snprintf(buf, sizeof(buf), "Line1 %s (%s V)", line1OK ? "OK" : "FAIL", v_str);
  writeLog(buf);
}
if (prev2 != line2OK) {
  char buf[60];
  char v_str[10];
  dtostrf(lastVoltage2, 5, 1, v_str);
  snprintf(buf, sizeof(buf), "Line2 %s (%s V)", line2OK ? "OK" : "FAIL", v_str);
  writeLog(buf);
}
  
  switch (currentSource) {
    case LINE1:
      if (!line1OK && line2OK) { switchToLine(LINE2); writeLog("AVR switched to LINE2"); }
      else if (!line1OK && !line2OK) { switchToLine(NONE); writeLog("No active line"); }
      break;
    case LINE2:
      if (!line2OK && line1OK) { switchToLine(LINE1); writeLog("AVR switched to LINE1"); }
      else if (!line2OK && !line1OK) { switchToLine(NONE); writeLog("No active line"); }
      break;
    case NONE:
      if (line1OK) { switchToLine(LINE1); writeLog("Line1 activated (was NONE)"); }
      else if (line2OK) { switchToLine(LINE2); writeLog("Line2 activated (was NONE)"); }
      break;
  }
  lastCheck = millis();
}

void switchToLine(Source line) {
  switch (line) {
    case LINE1: digitalWrite(RELAY_1, HIGH); digitalWrite(RELAY_2, HIGH); currentSource = LINE1; break;
    case LINE2: digitalWrite(RELAY_1, LOW);  digitalWrite(RELAY_2, LOW);  currentSource = LINE2; break;
    case NONE: digitalWrite(RELAY_1, HIGH); digitalWrite(RELAY_2, HIGH); currentSource = NONE; break;
  }
  delay(50);
}

void handleButton() {
  static unsigned long lastDebounceTime = 0;
  static bool lastButtonState = HIGH;
  static bool buttonProcessed = false;
  
  bool currentReading = digitalRead(BUTTON_PIN);
  
  // Если состояние изменилось, сбрасываем таймер
  if (currentReading != lastButtonState) {
    lastDebounceTime = millis();
    lastButtonState = currentReading;
    buttonProcessed = false;   // новое нажатие ещё не обработано
  }
  
  // Если прошло 200 мс и кнопка всё ещё нажата, и мы её ещё не обработали
  if ((millis() - lastDebounceTime) > 200 && currentReading == LOW && !buttonProcessed) {
    buttonProcessed = true;   // отметим, что нажатие обработано
    
    writeLog("Button pressed");
    if (currentMode == AUTO_MODE) {
      currentMode = MANUAL_MODE;
      manualModeStartTime = millis();
      writeLog("Manual mode activated");
    } else {
      manualModeStartTime = millis();
    }
    
    // Переключение линии
    if (currentSource == LINE1) {
      switchToLine(LINE2);
      writeLog("Manual switch to LINE2");
    } else if (currentSource == LINE2) {
      switchToLine(LINE1);
      writeLog("Manual switch to LINE1");
    } else {
      switchToLine(LINE1);
      writeLog("Manual LINE1 (was NONE)");
    }
  }
}
// ==================== ЛОГИ (SD) ====================
void writeLog(const char* msg) {
  File f = SD.open("log.csv", FILE_WRITE);
  if (f) {
    f.print(getTimestamp());
    f.print(",");
    f.println(msg);
    f.close();
  }
  Serial.print(getTimestamp());
  Serial.print(",");
  Serial.println(msg);
}
void writeLog(String msg) { writeLog(msg.c_str()); }

String getTimestamp() {
  unsigned long ms = millis();
  unsigned long sec = ms / 1000;
  unsigned long min = sec / 60;
  unsigned long hrs = min / 60;
  unsigned long days = hrs / 24;
  char buf[30];
  sprintf(buf, "%lud %02lu:%02lu:%02lu", days, hrs % 24, min % 60, sec % 60);
  return String(buf);
}

// ==================== ВЕБ-СЕРВЕР ====================
void handleWebClient() {
  EthernetClient client = server.available();
  if (!client) return;
  String request = "";
  bool blank = true;
  while (client.connected() && client.available()) {
    char c = client.read();
    request += c;
    if (c == '\n' && blank) break;
    if (c == '\n') blank = true;
    else if (c != '\r') blank = false;
  }
  if (request.startsWith("GET /status")) sendJsonStatus(client);
  else if (request.indexOf("GET /control?line=1") >= 0) {
    if (currentMode == AUTO_MODE) { currentMode = MANUAL_MODE; manualModeStartTime = millis(); writeLog("Web: manual mode"); }
    else manualModeStartTime = millis();
    switchToLine(LINE1);
    writeLog("Web: switch to LINE1");
    sendRedirect(client);
  }
  else if (request.indexOf("GET /control?line=2") >= 0) {
    if (currentMode == AUTO_MODE) { currentMode = MANUAL_MODE; manualModeStartTime = millis(); writeLog("Web: manual mode"); }
    else manualModeStartTime = millis();
    switchToLine(LINE2);
    writeLog("Web: switch to LINE2");
    sendRedirect(client);
  }
  else if (request.indexOf("GET /control?mode=auto") >= 0) {
    if (currentMode != AUTO_MODE) { currentMode = AUTO_MODE; manualModeStartTime = 0; writeLog("Web: AUTO mode set"); }
    sendRedirect(client);
  }
  else if (request.indexOf("GET /control?mode=manual") >= 0) {
    if (currentMode != MANUAL_MODE) { currentMode = MANUAL_MODE; manualModeStartTime = millis(); writeLog("Web: MANUAL mode set"); }
    sendRedirect(client);
  }
  else if (request.indexOf("GET /log") >= 0) sendLogFile(client);
  else sendHtmlPage(client);
  delay(1);
  client.stop();
}

void sendHtmlPage(EthernetClient &client) {
  client.println(F("HTTP/1.1 200 OK"));
  client.println(F("Content-Type: text/html; charset=utf-8"));
  client.println(F("Connection: close"));
  client.println();
    client.print(F(
    "<!DOCTYPE html><html><head><meta charset=\"UTF-8\"><title>AVR Controller</title>"
    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
    "<style>body{font-family:Arial;margin:20px;background:#f0f0f0;}"
    ".card{max-width:800px;margin:auto;background:#fff;padding:20px;border-radius:10px;}"
    "button{padding:10px 20px;margin:5px;background:#007bff;color:#fff;border:0;border-radius:5px;cursor:pointer;}"
    "button.d{background:#dc3545}button.s{background:#28a745}"
    "table{width:100%;border-collapse:collapse}td,th{padding:8px;border-bottom:1px solid #ddd}"
    "</style>"
    "<script>function update(){fetch('/status').then(r=>r.json()).then(d=>{"
    "document.getElementById('mode').innerText=d.mode;"
    "document.getElementById('src').innerText=d.source;"
    "document.getElementById('u1').innerText=d.v1+' V';"
    "document.getElementById('u2').innerText=d.v2+' V';"
    "document.getElementById('l1').innerText=d.line1?'OK':'BAD';"
    "document.getElementById('l2').innerText=d.line2?'OK':'BAD';"
    "if(d.rt)document.getElementById('timer').innerText=d.rt+'s';"
    "else document.getElementById('timer').innerText='—';});}"
    "setInterval(update,3000);window.onload=update;</script></head><body>"
    "<div class='card'><h2>Automated Transfer Switch (AVR)</h2>"
    "<div><h3>Status</h3><table>"
    "<tr><th>Mode:</th><td id='mode'>-</td></tr>"
    "<tr><th>Active source:</th><td id='src'>-</td></tr>"
    "<tr><th>Return in (manual):</th><td id='timer'>-</td></tr>"
    "</table></div><div><h3>Voltage</h3><table>"
    "<tr><th>Line1:</th><td id='u1'>-</td><td id='l1'>-</td></tr>"
    "<tr><th>Line2:</th><td id='u2'>-</td><td id='l2'>-</td></tr>"
    "</table></div><div>"
    "<button onclick=\"location.href='/control?line=1'\">Switch to LINE1</button>"
    "<button onclick=\"location.href='/control?line=2'\">Switch to LINE2</button>"
    "<button class='s' onclick=\"location.href='/control?mode=auto'\">AUTO mode</button>"
    "<button class='d' onclick=\"location.href='/control?mode=manual'\">MANUAL mode</button>"
    "</div><hr><a href='/log'>Download log (CSV)</a></div></body></html>"));
}


void sendJsonStatus(EthernetClient &client) {
  client.println(F("HTTP/1.1 200 OK"));
  client.println(F("Content-Type: application/json"));
  client.println(F("Connection: close"));
  client.println();
  client.print(F("{\"mode\":\""));
  client.print(currentMode == AUTO_MODE ? "AUTO" : "MANUAL");
  client.print(F("\",\"source\":\""));
  if (currentSource == LINE1) client.print("LINE1");
  else if (currentSource == LINE2) client.print("LINE2");
  else client.print("NONE");
  client.print(F("\",\"v1\":"));
  client.print(lastVoltage1);
  client.print(F(",\"v2\":"));
  client.print(lastVoltage2);
  client.print(F(",\"line1\":"));
  client.print(line1OK ? "true" : "false");
  client.print(F(",\"line2\":"));
  client.print(line2OK ? "true" : "false");
  if (currentMode == MANUAL_MODE && manualModeStartTime != 0) {
    unsigned long left = AUTO_RETURN_MS - (millis() - manualModeStartTime);
    if (left > 0 && left <= AUTO_RETURN_MS) {
      client.print(F(",\"rt\":"));
      client.print(left / 1000);
    }
  }
  client.println(F("}"));
}

void sendRedirect(EthernetClient &client) {
  client.println(F("HTTP/1.1 302 Found"));
  client.println(F("Location: /"));
  client.println(F("Connection: close"));
  client.println();
}

void sendLogFile(EthernetClient &client) {
  File f = SD.open("log.csv");
  if (!f) {
    client.println(F("HTTP/1.1 404 Not Found"));
    client.println(F("Content-Type: text/plain"));
    client.println(F("Connection: close"));
    client.println();
    client.println(F("Log file not found"));
    return;
  }
  client.println(F("HTTP/1.1 200 OK"));
  client.println(F("Content-Type: text/csv"));
  client.println(F("Connection: close"));
  client.println();
  while (f.available()) client.write(f.read());
  f.close();
}
