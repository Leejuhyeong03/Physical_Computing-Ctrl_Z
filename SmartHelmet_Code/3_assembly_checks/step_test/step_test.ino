// =====================================================================
//  스마트 안전모 - 조립 순서대로 하나씩 확인 (ESP32-C3 Super Mini)
//  보드 설정: ESP32C3 Dev Module, USB CDC On Boot = Enabled
//  시리얼 모니터: 115200 baud, 줄 끝 "새 줄"
//
//  설계도 v2 기준: 보드는 브레드보드 맨 아래 23~30번 줄 (5V = c30, USB-C 아래)
//  부품 번호 = 왼쪽 위부터 반시계 방향
//
//    0 전원        3 GSR         6 MAX30102    9 빨강 LED
//    1 DS18B20 ×2  4 GPS         7 MPU-9250
//    2 MQ-3        5 DHT22       8 VL53L1X
//
//  사용법: 한 번만 업로드 → 0번부터 부품을 꽂고 번호 입력 + Enter
//          → "통과"가 뜨면 다음 번호 부품을 꽂고 다음 번호 입력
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
#define PIN_LED_R    7
#define PIN_SDA      6
#define PIN_SCL      5

OneWire oneWire(PIN_ONEWIRE);
DallasTemperature temps(&oneWire);
DHT dht(PIN_DHT, DHT22);
MAX30105 hr;
VL53L1X tof;
TinyGPSPlus gps;
HardwareSerial GPSSerial(1);

const char* NAMES[] = {"전원", "DS18B20 ×2", "MQ-3", "GSR", "GPS", "DHT22",
                       "MAX30102", "MPU-9250", "VL53L1X", "빨강 LED"};
int mode = -1;
bool ready = false, passed = false;
uint32_t modeStart = 0, last = 0;

bool i2cHas(uint8_t addr) { Wire.beginTransmission(addr); return Wire.endTransmission() == 0; }

void menu() {
  Serial.println("\n============= 번호 입력 후 Enter (왼쪽 위부터 반시계) =============");
  Serial.println(" 0 전원        3 GSR         6 MAX30102    9 빨강 LED");
  Serial.println(" 1 DS18B20 ×2  4 GPS         7 MPU-9250");
  Serial.println(" 2 MQ-3        5 DHT22       8 VL53L1X");
  Serial.println("===================================================================");
}

void pass(const char* why) {
  if (passed) return;
  passed = true;
  Serial.printf("\n  ✔ %d번 %s 통과 (%s)\n", mode, NAMES[mode], why);
  if (mode < 9) Serial.printf("  → 다음: %d번 %s 를 꽂고 %d 입력\n\n", mode + 1, NAMES[mode + 1], mode + 1);
  else          Serial.println("  → 모든 부품 조립 완료! hardware_test.ino로 전체 점검\n");
}

// ---------- 번호별 배선 안내 + 초기화 ----------
void startMode(int m) {
  mode = m; ready = false; passed = false; modeStart = millis(); last = 0;
  Serial.println();
  switch (m) {
    case 0:
      Serial.println("[0] 전원");
      Serial.println("  보드: 왼쪽 핀 c23~c30, 오른쪽 핀 h23~h30 (5V가 c30, USB-C가 아래)");
      Serial.println("  점퍼: 3.3V a28 → 왼쪽 + 레일, GND a29 → 왼쪽 − 레일");
      Serial.println("        1번 줄에서 왼쪽 + ↔ 오른쪽 +, 왼쪽 − ↔ 오른쪽 −");
      {
        // I2C 선 진단: 센서 모듈이 전원을 받고 있으면 모듈의 풀업 때문에 SDA·SCL이 HIGH
        Wire.end();
        pinMode(PIN_SDA, INPUT_PULLDOWN); pinMode(PIN_SCL, INPUT_PULLDOWN); delay(5);
        int sda = digitalRead(PIN_SDA), scl = digitalRead(PIN_SCL);
        Wire.begin(PIN_SDA, PIN_SCL);
        Serial.printf("  I2C 선 진단: SDA(6번 핀) %s, SCL(5번 핀) %s\n",
                      sda ? "HIGH 정상" : "LOW", scl ? "HIGH 정상" : "LOW");
        if (!sda && !scl)
          Serial.println("  → 둘 다 LOW: I2C 모듈이 전원을 못 받거나(오른쪽 레일·1번 줄 점퍼), 보드→18·19번 줄 점퍼(i29→j18, i30→j19)가 안 닿음");
        else if (!sda || !scl)
          Serial.println("  → 하나만 LOW: LOW인 쪽 점퍼 줄 번호 확인 (5번 핀 줄 i30→j19, 6번 핀 줄 i29→j18)");
        else
          Serial.println("  → 선은 정상. 주소가 안 보이면 SDA·SCL이 서로 바뀌었는지 확인");
      }
      ready = true;
      break;
    case 1:
      Serial.println("[1] DS18B20 ×2 (왼쪽 맨 위)");
      Serial.println("  노랑 DQ: A → c8, B → b8 / 빨강 → + 레일 / 검정 → − 레일");
      Serial.println("  4.7kΩ d5 ↔ d8, 점퍼 a5 → + 레일, 점퍼 a8 → a25 (GPIO2)");
      {
        // 진단 1: 풀업 경로 (+ 레일 → a5 → 4.7kΩ → 8번 줄 → a8 → a25 → GPIO2)
        pinMode(PIN_ONEWIRE, INPUT_PULLDOWN); delay(5);
        int pullup = digitalRead(PIN_ONEWIRE);
        pinMode(PIN_ONEWIRE, INPUT);
        Serial.printf("  진단1 풀업 경로: %s\n", pullup ? "OK (GPIO2까지 3.3V가 옴)"
                      : "끊김! + 레일 전원, 점퍼 a5→+레일, 4.7kΩ d5·d8, 점퍼 a8→a25 중 하나");
        // 진단 2: 센서 응답 (리셋 펄스 후 센서가 선을 잡아당기는지)
        bool presence = oneWire.reset();
        Serial.printf("  진단2 센서 응답: %s\n", presence ? "있음"
                      : "없음 → 노랑 선이 8번 줄에 꽂혔는지, 빨강·검정이 레일에 닿는지, 선 끝 접촉 확인");
        if (pullup && !presence) Serial.println("  → 풀업은 정상이니 프로브 선 쪽 문제 (색 순서·접촉)");
        if (!pullup)             Serial.println("  → 프로브보다 브레드보드 배선 먼저 고칠 것");
      }
      temps.begin();
      Serial.printf("  발견: %d개 (2개여야 함)\n", temps.getDeviceCount());
      if (temps.getDeviceCount() == 0) { Serial.println("  ! 0개: 위 진단 결과 참고"); break; }
      ready = true;
      break;
    case 2:
      Serial.println("[2] MQ-3");
      Serial.println("  VCC → b30 (5V), GND → − 레일, AO → a12");
      Serial.println("  10kΩ① c12 ↔ c15, 10kΩ② b15 ↔ b17, 점퍼 a17 → − 레일, 점퍼 a15 → a24 (GPIO1)");
      Serial.println("  ※ 10kΩ 두 개 없이 AO를 GPIO1에 바로 꽂으면 보드 손상 위험");
      ready = true;
      break;
    case 3:
      Serial.println("[3] Grove GSR");
      Serial.println("  VDD → + 레일, GND → − 레일, SIG → b23 (GPIO0), TP4 비움");
      Serial.println("  전극을 손가락 두 개에 감고 확인");
      ready = true;
      break;
    case 4:
      Serial.println("[4] NEO-6M GPS");
      Serial.println("  VCC → + 레일, GND → − 레일, TX → b26 (GPIO3), RX 비움");
      GPSSerial.begin(9600, SERIAL_8N1, PIN_GPS_RX, -1);
      Serial.println("  글자가 들어오면 통과 (위치는 창가·실외에서 몇 분 걸림)");
      ready = true;
      break;
    case 5:
      Serial.println("[5] DHT22 (왼쪽 맨 아래)");
      Serial.println("  OUT → b27 (GPIO4), + → + 레일, − → − 레일");
      dht.begin();
      ready = true;
      break;
    case 6:
      Serial.println("[6] MAX30102 (오른쪽 맨 아래)");
      Serial.println("  처음 I2C 센서라 점퍼 먼저: i29 → j18 (SDA, GPIO6), i30 → j19 (SCL, GPIO5)");
      Serial.println("  SDA → f18, SCL → f19, VIN → + 레일, GND → − 레일, INT 비움");
      if (!i2cHas(0x57)) { Serial.println("  ! 0x57 없음: SDA·SCL 바뀜, 점퍼 j18·j19, 전원 확인"); break; }
      if (!hr.begin(Wire, I2C_SPEED_FAST)) { Serial.println("  ! 초기화 실패"); break; }
      hr.setup(); hr.setPulseAmplitudeRed(0x0A);
      Serial.println("  0x57 발견. 손가락을 올리면 통과");
      ready = true;
      break;
    case 7:
      Serial.println("[7] MPU-9250");
      Serial.println("  SDA → g18, SCL → g19, VCC → + 레일, GND → − 레일, 나머지 비움");
      if (!i2cHas(0x68)) { Serial.println("  ! 0x68 없음: g18·g19, 전원 확인 (0x69면 AD0 핀을 비울 것)"); break; }
      Wire.beginTransmission(0x68); Wire.write(0x6B); Wire.write(0); Wire.endTransmission();
      Wire.beginTransmission(0x68); Wire.write(0x1C); Wire.write(0x10); Wire.endTransmission();
      Wire.beginTransmission(0x68); Wire.write(0x1B); Wire.write(0x08); Wire.endTransmission();
      ready = true;
      break;
    case 8:
      Serial.println("[8] VL53L1X (오른쪽 위)");
      Serial.println("  SDA → h18, SCL → h19, VIN → + 레일, GND → − 레일, 나머지 비움");
      if (!i2cHas(0x29)) { Serial.println("  ! 0x29 없음: h18·h19, 전원 확인"); break; }
      tof.setTimeout(200);
      if (!tof.init()) { Serial.println("  ! 초기화 실패 (USB를 뺐다 다시 꽂기)"); break; }
      tof.setDistanceMode(VL53L1X::Short); tof.startContinuous(50);
      Serial.println("  0x29 발견. 손을 5~30cm 앞에 대면 통과");
      ready = true;
      break;
    case 9:
      Serial.println("[9] 빨강 LED (오른쪽 맨 위)");
      Serial.println("  점퍼 j28 → j13 (GPIO7), 220Ω i13 ↔ i15, 긴 다리 j15, 짧은 다리 오른쪽 − 레일");
      pinMode(PIN_LED_R, OUTPUT);
      Serial.println("  깜빡이는 게 보이면 y 입력 (안 켜지면 LED를 뒤집어 꽂기)");
      ready = true;
      break;
    default:
      mode = -1; menu(); return;
  }
  if (ready) Serial.println("  ── 실시간 값 ──");
  else       Serial.println("  배선을 고친 뒤 같은 번호를 다시 입력");
}

// ---------- 실시간 값 + 자동 통과 판정 ----------
void runMode() {
  if (!ready) return;
  uint32_t now = millis();
  if (mode == 4) while (GPSSerial.available()) gps.encode(GPSSerial.read());
  if (now - last < 500) return;
  last = now;

  switch (mode) {
    case 0: {
      Serial.print("  I2C:");
      int n = 0;
      for (uint8_t a = 1; a < 127; a++) if (i2cHas(a)) { Serial.printf(" 0x%02X", a); n++; }
      Serial.println(n ? "" : " 없음 (아직 I2C 센서를 안 꽂았으면 정상)");
      pass("보드가 응답함");
      last = now + 1500;
      break;
    }
    case 1: {
      temps.requestTemperatures();
      float a = temps.getTempCByIndex(0), b = temps.getTempCByIndex(1);
      Serial.printf("  센서1 %.2f°C   센서2 %.2f°C", a, b);
      if (a < -100 || b < -100) Serial.print("   ! -127 = 읽기 실패 (노랑 선 확인)");
      else Serial.print("   ← A를 손으로 쥐어 어느 쪽이 오르는지 확인");
      Serial.println();
      if (temps.getDeviceCount() == 2 && a > -100 && b > -100) pass("2개 모두 온도 읽힘");
      break;
    }
    case 2: {
      int v = analogRead(PIN_MQ3);
      Serial.printf("  MQ-3 %4d  (켠 지 %lu초)", v, (unsigned long)((now - modeStart) / 1000));
      if (v >= 4000) Serial.print("   ! 최대치: 10kΩ 분배 확인. 바로 USB 분리!");
      else if (v < 20) Serial.print("   - 0 근처: AO 선(a12)·5V(b30) 확인");
      Serial.println();
      if (v >= 20 && v < 4000 && now - modeStart > 3000) pass("정상 범위 (예열 1~2분 뒤 안정)");
      break;
    }
    case 3: {
      int v = analogRead(PIN_GSR);
      Serial.printf("  GSR %4d", v);
      if (v >= 4000) Serial.print("   ! 최대치: VDD가 + 레일(3.3V)인지 확인");
      else if (v < 50) Serial.print("   - 전극을 손가락에 감기");
      Serial.println();
      if (v >= 50 && v < 4000) pass("전극 신호 읽힘");
      break;
    }
    case 4: {
      unsigned long c = gps.charsProcessed();
      Serial.printf("  글자 %lu  위성 %d", c, gps.satellites.isValid() ? (int)gps.satellites.value() : 0);
      if (gps.location.isValid()) Serial.printf("  위도 %.6f 경도 %.6f", gps.location.lat(), gps.location.lng());
      else if (c < 10 && now - modeStart > 3000) Serial.print("   ! 글자 없음: TX → b26, 전원 확인");
      Serial.println();
      if (c > 100) pass("GPS 문장 수신 (위치는 실외에서 확인)");
      last = now + 500;
      break;
    }
    case 5: {
      float t = dht.readTemperature(), h = dht.readHumidity();
      if (isnan(t)) Serial.println("  ! 읽기 실패: OUT → b27, +·− 방향 확인 (처음 2초는 정상)");
      else { Serial.printf("  온도 %.1f°C  습도 %.0f%%\n", t, h); pass("온습도 읽힘"); }
      last = now + 1500;
      break;
    }
    case 6: {
      long ir = hr.getIR();
      Serial.printf("  IR %7ld   %s\n", ir, ir > 50000 ? "접촉 O" : "접촉 X (손가락 올리기)");
      if (ir > 50000) pass("피부 접촉 감지");
      last = now - 300;
      break;
    }
    case 7: {
      Wire.beginTransmission(0x68); Wire.write(0x3B); Wire.endTransmission(false);
      if (Wire.requestFrom(0x68, 14) != 14) { Serial.println("  ! 읽기 실패"); break; }
      int16_t v[7];
      for (int i = 0; i < 7; i++) v[i] = (Wire.read() << 8) | Wire.read();
      float ax = v[0] / 4096.0, ay = v[1] / 4096.0, az = v[2] / 4096.0;
      float gx = v[4] / 65.5, gy = v[5] / 65.5, gz = v[6] / 65.5;
      float a = sqrt(ax*ax + ay*ay + az*az), g = sqrt(gx*gx + gy*gy + gz*gz);
      Serial.printf("  가속도 합 %4.2fg | 회전 %6.1f°/s | %s\n", a, g, g > 8 ? "움직임" : "가만히");
      if (fabs(a - 1.0) < 0.2) pass("가만히 둘 때 약 1g");
      break;
    }
    case 8: {
      if (!tof.dataReady()) break;
      int mm = tof.read(false);
      Serial.printf("  거리 %4d mm\n", mm);
      if (mm > 0 && mm < 300) pass("가까운 물체 감지");
      break;
    }
    case 9: {
      static bool on = false;
      on = !on; digitalWrite(PIN_LED_R, on);
      Serial.println(on ? "  LED 켜짐" : "  LED 꺼짐");
      last = now + 500;
      break;
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Wire.begin(PIN_SDA, PIN_SCL);
  analogReadResolution(12);
  Serial.println("\n===== 스마트 안전모 조립 확인 (설계도 v2) =====");
  menu();
}

void loop() {
  if (Serial.available()) {
    String s = Serial.readStringUntil('\n');
    s.trim();
    if (s.length()) {
      if ((s[0] == 'y' || s[0] == 'Y') && mode == 9) pass("LED 깜빡임 확인");
      else startMode(isDigit(s[0]) ? s.toInt() : -1);
    }
  }
  runMode();
}
