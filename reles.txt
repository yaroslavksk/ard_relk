
// Пины подключения
const int VOLTAGE_1_PIN = A0;      // ZMPT101B для линии 1
const int VOLTAGE_2_PIN = A1;      // ZMPT101B для линии 2
const int BUTTON_PIN = 3;          // Кнопка переключения
const int RELAY_1 = 2;             // Реле линии 1
const int RELAY_2 = 4;             // Реле линии 2

// Настройки
const float VOLTAGE_MIN = 1.0;   // Минимальное рабочее напряжение
const float VOLTAGE_MAX = 250.0;   // Максимальное рабочее напряжение
const float CALIBRATION = 0.065;   // Калибровочный коэффициент для ZMPT101B
const int SAMPLES = 10;           // Количество выборок для измерения

// Переменные состояния
enum Mode {AUTO_MODE, MANUAL_MODE};
Mode currentMode = AUTO_MODE;

enum Source {LINE1, LINE2, NONE};
Source currentSource = NONE;

bool buttonPressed = false;
bool lastButtonState = HIGH;
unsigned long lastDebounceTime = 0;
const unsigned long DEBOUNCE_DELAY = 50;

// Прототипы функций
float readVoltage(int pin);
void checkLines();
void switchToLine(Source line);
void handleButton();
void sendStatus();

void setup() {
  pinMode(RELAY_1, OUTPUT);
  pinMode(RELAY_2, OUTPUT);
  pinMode(3, INPUT_PULLUP);
  
  // Изначально все реле выключены
  digitalWrite(RELAY_1, HIGH);  // HIGH = выключено 
  digitalWrite(RELAY_2, HIGH);
  
  Serial.begin(9600);
  Serial.println("Система АВР запущена");
  Serial.println("Режим: АВТОМАТИЧЕСКИЙ");
}

void loop() {
  // 1. Обработка кнопки
  int reading = digitalRead(3);
  //Serial.println(digitalRead(3));  // Должно быть 1, при нажатии - 0
 // delay(100);
  handleButton();
  
  // 2. В автоматическом режиме - контроль напряжения
  if (currentMode == AUTO_MODE) {
    checkLines();
  }
  
  // 3. Отправка статуса
  sendStatus();
  
  delay(100); // Основная задержка
}

// Чтение напряжения с ZMPT101B
float readVoltage(int pin) {
  float sum = 0;
  
  // Чтение нескольких выборок для точности
  for (int i = 0; i < SAMPLES; i++) {
    int rawValue = analogRead(pin);
    // Преобразование в напряжение (зависит от калибровки)
    float voltage = (rawValue - 512) * CALIBRATION;
    sum += abs(voltage);  // Берем модуль для переменного напряжения
    delay(1);
  }
  
  return sum / SAMPLES;
}

// Проверка доступности линий
void checkLines() {
  static unsigned long lastCheck = 0;
  
  if (millis() - lastCheck < 1000) return; // Проверяем раз в секунду
  
  float voltage1 = readVoltage(VOLTAGE_1_PIN);
  float voltage2 = readVoltage(VOLTAGE_2_PIN);
  
  bool line1OK = (voltage1 >= VOLTAGE_MIN && voltage1 <= VOLTAGE_MAX);
  bool line2OK = (voltage2 >= VOLTAGE_MIN && voltage2 <= VOLTAGE_MAX);
  
  // Логирование напряжения
  Serial.print("U1=");
  Serial.print(voltage1);
  Serial.print("V, U2=");
  Serial.print(voltage2);
  Serial.print("V, L1=");
  Serial.print(line1OK ? "OK" : "BAD");
  Serial.print(", L2=");
  Serial.println(line2OK ? "OK" : "BAD");
  
  // Логика переключения
  switch (currentSource) {
    case LINE1:
      if (!line1OK && line2OK) {
        switchToLine(LINE2);
        Serial.println("АВР: Переключение на линию 2");
      } else if (!line1OK && !line2OK) {
        switchToLine(NONE);
        Serial.println("АВР: Нет рабочей линии");
      }
      break;
      
    case LINE2:
      if (!line2OK && line1OK) {
        switchToLine(LINE1);
        Serial.println("АВР: Переключение на линию 1");
      } else if (!line2OK && !line1OK) {
        switchToLine(NONE);
        Serial.println("АВР: Нет рабочей линии");
      }
      break;
      
    case NONE:
      // Выбор линии при запуске
      if (line1OK) {
        switchToLine(LINE1);
        Serial.println("АВР: Включение линии 1");
      } else if (line2OK) {
        switchToLine(LINE2);
        Serial.println("АВР: Включение линии 2");
      }
      break;
  }
  
  lastCheck = millis();
}

// Переключение на указанную линию
void switchToLine(Source line) {
  // Выключить все реле
  digitalWrite(RELAY_1, HIGH);
  digitalWrite(RELAY_2, HIGH);
  
  delay(100); // Задержка между переключениями
  
  // Включить нужную линию
  switch (line) {
    case LINE1:
      digitalWrite(RELAY_1, LOW);
      currentSource = LINE1;
      break;
      
    case LINE2:
      digitalWrite(RELAY_2, LOW);
      currentSource = LINE2;
      break;
      
    case NONE:
      currentSource = NONE;
      break;
  }
}

void handleButton() {
  int reading = digitalRead(3);
  
  // Простой антидребезг
  static unsigned long lastPressTime = 0;
  static unsigned long manualModeStartTime = 0;
  static bool wasInManualMode = false;
  
  // Проверяем нажатие кнопки
  if (reading == LOW) {
    // Ждем, чтобы исключить дребезг
    if (millis() - lastPressTime > 300) {
      lastPressTime = millis();
      
      Serial.println("Кнопка нажата!");
      
      // Если были в авторежиме - переходим в ручной
      if (currentMode == AUTO_MODE) {
        currentMode = MANUAL_MODE;
        manualModeStartTime = millis(); // Запоминаем время входа в ручной режим
        wasInManualMode = true;
        Serial.println("Режим: РУЧНОЙ");
      }
      
      // В любом случае переключаем электроввод
      if (currentSource == LINE1) {
        switchToLine(LINE2);
        Serial.println("Переключено на линию 2");
      } else if (currentSource == LINE2) {
        switchToLine(LINE1);
        Serial.println("Переключено на линию 1");
      } else {
        // Если ни одна линия не активна
        switchToLine(LINE1);
        Serial.println("Включена линия 1");
      }
    }
  }
  
  // Автоматический возврат в авторежим через 10 секунд
  if (currentMode == MANUAL_MODE) {
    if (millis() - manualModeStartTime > 10000) { // 10 секунд = 10000 мс
      currentMode = AUTO_MODE;
      Serial.println("Автоматический возврат в АВТО режим");
    }
  }
}
// Отправка статуса
void sendStatus() {
  static unsigned long lastStatusTime = 0;
  
  if (millis() - lastStatusTime < 5000) return; // Отправляем раз в 5 секунд
  
  String status = "STATUS:";
  status += "MODE=";
  status += (currentMode == AUTO_MODE) ? "AUTO" : "MANUAL";
  status += ",SOURCE=";
  
  switch (currentSource) {
    case LINE1: status += "LINE1"; break;
    case LINE2: status += "LINE2"; break;
    case NONE: status += "NONE"; break;
  }
  
  status += ",TIME=";
  status += millis();
  
  Serial.println(status);
  lastStatusTime = millis();
}