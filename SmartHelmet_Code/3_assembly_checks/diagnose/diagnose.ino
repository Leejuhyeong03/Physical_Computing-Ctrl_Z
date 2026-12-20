// =====================================================================
//  스마트 안전모 - 문제 진단 코드 (ESP32-C3 Super Mini)
//  보드 설정: ESP32C3 Dev Module, USB CDC On Boot = Enabled, 115200
//
//  센서마다 "정상 / 주의 / 실패"와 그 원인을 자동으로 판단해서 표로 출력한다.
//  시리얼 모니터에 r 입력 + Enter → 다시 진단
//
//  현재 설계 핀: GSR 0 / MQ-3 1 / DS18B20 2 / GPS 3 / DHT22 4
//               I2C SDA 6, SCL 5 / 빨강 LED 7
//
//  필요한 라이브러리: OneWire, DallasTemperature, DHT sensor library,
//  Adafruit Unified Sensor, SparkFun MAX3010x, VL53L1X (Pololu), TinyGPSPlus
// =====================================================================

#include <Wire.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <DHT.h>
#include <MAX30105.h>
#include <VL53L1X.h>
#include <TinyGPSPlus.h>

#define PIN_GSR      0
#define PIN_MQ3      1
#define PIN_ONEWIRE  2
#define PIN_GPS_RX   3
#define PIN_DHT      4
#define PIN_SDA      6
#define PIN_SCL      5
#define PIN_LED_R    7
#define OLD_SDA      8     // 예전 설계 핀 (팀원 코드가 이걸 쓰는지 확인용)
#define OLD_SCL      9

OneWire oneWire(PIN_ONEWIRE);
DallasTemperature temps(&oneWire);
DHT dht(PIN_DHT, DHT22);
MAX30105 hr;
VL53L1X tof;
TinyGPSPlus gps;
HardwareSerial GPSSerial(1);

// ---------- 결과 표 ----------
struct Row { const char* name; int level; String value, cause; };   // level 0 정상, 1 주의, 2 실패
Row rows[12];
int nRows = 0;
void add(const char* name, int level, String value, String cause) {
  if (nRows < 12) rows[nRows++] = {name, level, value, cause};
}
const char* mark(int l) { return l == 0 ? "정상" : (l == 1 ? "주의" : "실패"); }

bool i2cHas(uint8_t a) { Wire.beginTransmission(a); return Wire.endTransmission() == 0; }

// 지정한 핀 쌍에서 선 상태와 장치 목록 확인
void probeBus(int sda, int scl, bool& lineOk, bool& f57, bool& f68, bool& f29, bool& f69) {
  Wire.end();
  pinMode(sda, INPUT_PULLDOWN); pinMode(scl, INPUT_PULLDOWN); delay(5);
  lineOk = digitalRead(sda) && digitalRead(scl);
  Wire.begin(sda, scl);
  Wire.setTimeOut(50);
  f57 = i2cHas(0x57); f68 = i2cHas(0x68); f29 = i2cHas(0x29); f69 = i2cHas(0x69);
}

// ---------- 1. I2C 세 센서 ----------
void checkI2C() {
  Serial.println("[1/7] I2C 확인 (지금 핀 6·5, 예전 핀 8·9 둘 다)");
  bool ok65, a57, a68, a29, a69, ok89, b57, b68, b29, b69;
  probeBus(OLD_SDA, OLD_SCL, ok89, b57, b68, b29, b69);
  probeBus(PIN_SDA, PIN_SCL, ok65, a57, a68, a29, a69);   // 마지막은 현재 핀으로 남겨 둠

  String busNote = "";
  if (!a57 && !a68 && !a29 && (b57 || b68 || b29))
    busNote = "센서가 예전 핀(8·9)에 연결됨 → 점퍼를 i29→j18, i30→j19로";
  else if (!ok65 && !a57 && !a68 && !a29)
    busNote = "SDA·SCL 선이 LOW → 센서 전원(오른쪽 레일, 좌우 레일 연결) 또는 점퍼 확인";
  else if (ok65 && !a57 && !a68 && !a29)
    busNote = "선은 정상인데 응답 없음 → SDA·SCL이 서로 바뀌었는지 확인";

  // MAX30102
  if (a57 && hr.begin(Wire, I2C_SPEED_STANDARD)) {
    hr.setup(); hr.setPulseAmplitudeRed(0x1F); hr.setPulseAmplitudeIR(0x1F);
    hr.enableDIETEMPRDY();
    float die = hr.readTemperature();
    Serial.println("      MAX30102: 5초 동안 손가락을 센서 창에 가볍게 올려 두세요...");
    long irMax = 0; uint32_t t = millis();
    while (millis() - t < 5000) { long ir = hr.getIR(); if (ir > irMax) irMax = ir; delay(20); }
    String v = "IR 최대 " + String(irMax) + ", 칩 온도 " + String(die, 1) + "°C";
    if (die > 50)          add("MAX30102", 2, v, "칩이 과열됨 → 전원 즉시 분리, VIN·GND 바뀜/쇼트 확인. 그래도 뜨거우면 모듈 손상");
    else if (irMax > 50000) add("MAX30102", 0, v, "손가락 감지됨");
    else if (irMax > 5000)  add("MAX30102", 1, v, "빛은 나오지만 약함 → 손가락을 창에 밀착. 계속 낮으면 LED 손상 의심");
    else                    add("MAX30102", 2, v, "IR이 거의 0 → LED 손상 가능성 (RD·IRD 핀 잘못 연결했던 영향)");
  } else add("MAX30102", 2, "0x57 없음", busNote.length() ? busNote : "MAX30102의 SDA f18·SCL f19·VIN·GND 확인");

  // MPU-9250
  if (a68) {
    Wire.beginTransmission(0x68); Wire.write(0x6B); Wire.write(0); Wire.endTransmission(); delay(50);
    Wire.beginTransmission(0x68); Wire.write(0x1C); Wire.write(0x10); Wire.endTransmission();
    Wire.beginTransmission(0x68); Wire.write(0x3B); Wire.endTransmission(false);
    if (Wire.requestFrom(0x68, 6) == 6) {
      int16_t x = (Wire.read() << 8) | Wire.read(), y = (Wire.read() << 8) | Wire.read(), z = (Wire.read() << 8) | Wire.read();
      float a = sqrt(sq(x / 4096.0) + sq(y / 4096.0) + sq(z / 4096.0));
      String v = "가속도 합 " + String(a, 2) + "g";
      if (a > 0.7 && a < 1.3) add("MPU-9250", 0, v, "가만히 둘 때 약 1g");
      else add("MPU-9250", 1, v, "1g에서 많이 벗어남 → 움직이는 중이었거나 칩 이상");
    } else add("MPU-9250", 2, "읽기 실패", "주소는 보이는데 데이터 안 옴 → 선 접촉 확인");
  } else if (a69) add("MPU-9250", 1, "0x69에서 발견", "AD0 핀이 3.3V에 닿음 → AD0 비우기");
  else add("MPU-9250", 2, "0x68 없음", busNote.length() ? busNote : "MPU-9250의 SDA g18·SCL g19·VCC·GND 확인");

  // VL53L1X
  if (a29) {
    tof.setTimeout(300);
    if (tof.init()) {
      tof.setDistanceMode(VL53L1X::Short); tof.startContinuous(50); delay(200);
      int mm = tof.read();
      if (tof.timeoutOccurred()) add("VL53L1X", 1, "측정 시간 초과", "센서 창을 가리는 것이 없는지 확인");
      else add("VL53L1X", 0, "거리 " + String(mm) + "mm", "손을 대면 값이 줄어야 함");
    } else add("VL53L1X", 2, "초기화 실패", "USB를 뺐다 다시 꽂기. 계속이면 모듈 문제");
  } else add("VL53L1X", 2, "0x29 없음", busNote.length() ? busNote : "VL53L1X의 SDA h18·SCL h19·VIN·GND 확인 (이전 테스트에선 잡혔으니 선 빠짐 의심)");
}

// ---------- 2. DS18B20 ----------
void checkDS() {
  Serial.println("[2/7] DS18B20 확인");
  pinMode(PIN_ONEWIRE, INPUT_PULLDOWN); delay(5);
  bool pull = digitalRead(PIN_ONEWIRE);
  pinMode(PIN_ONEWIRE, INPUT);
  bool present = oneWire.reset();
  temps.begin();
  int n = temps.getDeviceCount();
  String v = "발견 " + String(n) + "개";
  if (n > 0) {
    temps.requestTemperatures();
    v += ", " + String(temps.getTempCByIndex(0), 1) + "°C";
    if (n >= 2) v += " / " + String(temps.getTempCByIndex(1), 1) + "°C";
  }
  if (n == 2)        add("DS18B20", 0, v, "두 개 모두 정상");
  else if (n == 1)   add("DS18B20", 1, v, "하나만 잡힘 → 안 잡히는 센서의 DAT·VCC·GND 확인");
  else if (!pull)    add("DS18B20", 2, v, "풀업 경로 끊김 → 4.7kΩ, 그 위쪽 끝 → + 레일 점퍼, 8번 줄 → 보드 2번 핀 줄 점퍼");
  else if (!present) add("DS18B20", 2, v, "풀업 정상, 센서 무응답 → 모듈 핀 순서(VCC·DAT·GND), 선 접촉, 센서 손상");
  else               add("DS18B20", 2, v, "응답은 있는데 목록이 0 → 라이브러리 OneWire 2.3.8 이상인지 확인");
}

// ---------- 3. DHT22 ----------
void checkDHT() {
  Serial.println("[3/7] DHT22 확인 (2초)");
  dht.begin(); delay(2100);
  float t = dht.readTemperature(), h = dht.readHumidity();
  if (isnan(t)) add("DHT22", 2, "읽기 실패", "OUT → 보드 4번 핀 줄(b27), +·− 방향 확인");
  else add("DHT22", 0, String(t, 1) + "°C, " + String(h, 0) + "%", "");
}

// ---------- 4. GPS / 호흡 밴드 자리 ----------
void checkGPS() {
  Serial.println("[4/7] GPIO3 확인 (3초) - GPS인지 호흡 밴드인지 구분");
  GPSSerial.begin(9600, SERIAL_8N1, PIN_GPS_RX, -1);
  uint32_t t = millis(); int dollars = 0;
  while (millis() - t < 3000) while (GPSSerial.available()) { char c = GPSSerial.read(); if (c == '$') dollars++; gps.encode(c); }
  unsigned long ch = gps.charsProcessed();
  String v = "글자 " + String(ch) + ", 문장 " + String(dollars) + ", 위성 " + String(gps.satellites.isValid() ? gps.satellites.value() : 0);
  if (dollars >= 2) add("GPS", gps.location.isValid() ? 0 : 1, v,
                        gps.location.isValid() ? "위치 수신" : "배선 정상, 위치는 창가·실외에서 몇 분");
  else if (ch > 0)  add("GPS", 1, v, "글자는 오는데 GPS 문장이 아님 → 속도(9600) 또는 선 확인");
  else              add("GPS", 2, v, "글자 없음 → GPS TX → b26(GPIO3), VCC·GND 확인");
  add("호흡 밴드", 1, "설계에서 제외", "GPIO3은 GPS 자리. 호흡 밴드 코드가 있으면 GPS 신호를 잘못 읽게 됨");
}

// ---------- 5. 아날로그 (MQ-3, GSR) ----------
void checkAnalog() {
  Serial.println("[5/7] MQ-3, GSR 확인 (2초 평균)");
  long mq = 0, gs = 0, mqmv = 0;
  for (int i = 0; i < 40; i++) { mq += analogRead(PIN_MQ3); mqmv += analogReadMilliVolts(PIN_MQ3); gs += analogRead(PIN_GSR); delay(50); }
  mq /= 40; mqmv /= 40; gs /= 40;
  String v = "값 " + String(mq) + " (핀 " + String(mqmv) + "mV, AO 약 " + String(mqmv * 2 / 1000.0, 2) + "V), 켠 지 " + String(millis() / 1000) + "초";
  if (mq >= 4000)       add("MQ-3", 1, v, millis() < 300000 ? "예열 중이면 정상. 5분 뒤에도 4095면 10kΩ② → 4.7kΩ"
                                                             : "예열 후에도 최대 → 10kΩ②(b15↔b17)를 4.7kΩ으로");
  else if (mq < 30)     add("MQ-3", 2, v, "0 근처 → VCC(b30=5V), AO(a12), 점퍼 a15→a24 확인");
  else                  add("MQ-3", 0, v, "평상시 값 기록 → 알코올 솜 대서 오르는 값 보고 기준 정하기 (1600은 임시값)");

  String g = "값 " + String(gs);
  if (gs >= 4000)  add("GSR", 1, g, "최대치 → VDD가 3.3V(+ 레일)인지 확인");
  else if (gs < 50) add("GSR", 1, g, "0 근처 → 전극을 손가락에 감기, SIG → b23");
  else             add("GSR", 0, g, "");
}

// ---------- 6. LED ----------
void checkLED() {
  Serial.println("[6/7] 빨강 LED 3번 깜빡임 → 눈으로 확인");
  pinMode(PIN_LED_R, OUTPUT);
  for (int i = 0; i < 3; i++) { digitalWrite(PIN_LED_R, HIGH); delay(300); digitalWrite(PIN_LED_R, LOW); delay(300); }
  add("빨강 LED", 1, "3번 깜빡임 보냄", "안 켜졌으면 LED 방향(긴 다리 j15), 220Ω i13↔i15, 점퍼 j28→j13");
}

// ---------- 결과 출력 ----------
void report() {
  Serial.println("\n[7/7] ================= 진단 결과 =================");
  int bad = 0, warn = 0;
  for (int i = 0; i < nRows; i++) {
    Serial.printf(" %-4s | %-10s | %s\n", mark(rows[i].level), rows[i].name, rows[i].value.c_str());
    if (rows[i].cause.length()) Serial.printf("      |            → %s\n", rows[i].cause.c_str());
    if (rows[i].level == 2) bad++; else if (rows[i].level == 1) warn++;
  }
  Serial.printf("==================================================\n 실패 %d개, 주의 %d개. 다시 진단하려면 r + Enter\n\n", bad, warn);
}

void runAll() {
  nRows = 0;
  Serial.println("\n===== 스마트 안전모 문제 진단 시작 =====");
  checkI2C(); checkDS(); checkDHT(); checkGPS(); checkAnalog(); checkLED();
  report();
}

void setup() {
  Serial.begin(115200);
  uint32_t t = millis();
  while (!Serial && millis() - t < 3000) delay(10);
  delay(500);
  analogReadResolution(12);
  Wire.begin(PIN_SDA, PIN_SCL);
  runAll();
}

void loop() {
  if (Serial.available()) {
    char c = Serial.read();
    if (c == 'r' || c == 'R') runAll();
  }
}
