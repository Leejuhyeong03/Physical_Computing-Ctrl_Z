// =====================================================================
//  스마트 안전모 통합 회로 점검 스케치 (ESP32-C3 Super Mini)
//  보드 설정: ESP32C3 Dev Module, USB CDC On Boot = Enabled (시리얼 모니터용)
//  통합 설계도의 핀 그대로 모든 부품이 제대로 연결됐는지 한 번에 확인한다.
//  판단 로직은 없음. 센서 값과 "OK / 확인 필요"만 출력한다.
//
//  사용법: 업로드 -> 시리얼 모니터 115200 -> 시작 점검 결과 확인
//          -> 이후 1초마다 모든 센서 값이 한 줄씩 나옴
//          -> GPS는 창가·실외에서 위성을 잡는 데 몇 분 걸림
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

// ---------------- 통합 설계도 핀 ----------------
#define PIN_ONEWIRE  2    // DS18B20 x2
#define PIN_DHT      4   // DHT22
#define PIN_SDA      6   // I2C
#define PIN_SCL      5
#define PIN_GPS_RX   3   // NEO-6M TX가 들어오는 핀 (GPS RX는 연결 안 함)
#define PIN_GSR      0   // Grove GSR
#define PIN_MQ3      1   // MQ-3 (10k/10k 분배 후)
#define PIN_LED_R    7   // 빨강 LED 하나만
// GPIO10·20: 비어 있음 (부저·진동모터 뺌)
// GPIO8·9·21: 비어 있음 (I2C는 부팅 영향 없는 5·6번으로 옮김)

OneWire oneWire(PIN_ONEWIRE);
DallasTemperature temps(&oneWire);
DHT dht(PIN_DHT, DHT22);
MAX30105 hr;
VL53L1X tof;
TinyGPSPlus gps;
HardwareSerial GPSSerial(1);

bool hasMax = false, hasMpu = false, hasTof = false;
int dsCount = 0;
float accelLsb = 16384, gyroLsb = 131;

const char* ok(bool good) { return good ? "OK" : "확인 필요"; }

// ---------- 시작 점검 ----------
void scanI2C() {
  Serial.println("\n[1] I2C 스캔 (SDA 6, SCL 5)");
  int found = 0;
  for (uint8_t a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() != 0) continue;
    found++;
    const char* name = "알 수 없는 장치";
    if (a == 0x29) { name = "VL53L1X (착용)"; hasTof = true; }
    if (a == 0x57) { name = "MAX30102 (심박)"; hasMax = true; }
    if (a == 0x68) { name = "MPU-9250 (IMU)"; hasMpu = true; }
    if (a == 0x69) name = "IMU가 하나 더 있음? AD0 핀 확인 (IMU는 하나만)";
    Serial.printf("    0x%02X  %s\n", a, name);
  }
  if (!found) Serial.println("    장치 없음: SDA·SCL 바뀜, 3.3V·GND 연결, MAX30102 1.8V 풀업 문제 확인");
  Serial.printf("    VL53L1X %s / MAX30102 %s / MPU-9250 %s\n", ok(hasTof), ok(hasMax), ok(hasMpu));
}

void initMpu() {
  Wire.beginTransmission(0x68); Wire.write(0x6B); Wire.write(0); Wire.endTransmission();
  Wire.beginTransmission(0x68); Wire.write(0x1C); Wire.write(0x10); Wire.endTransmission();  // ±8g
  Wire.beginTransmission(0x68); Wire.write(0x1B); Wire.write(0x08); Wire.endTransmission();  // ±500°/s
  accelLsb = 4096; gyroLsb = 65.5;
}

bool readMpu(float& a, float& g) {
  Wire.beginTransmission(0x68); Wire.write(0x3B); Wire.endTransmission(false);
  if (Wire.requestFrom(0x68, 14) != 14) return false;
  int16_t v[7];
  for (int i = 0; i < 7; i++) v[i] = (Wire.read() << 8) | Wire.read();
  float ax = v[0] / accelLsb, ay = v[1] / accelLsb, az = v[2] / accelLsb;
  float gx = v[4] / gyroLsb, gy = v[5] / gyroLsb, gz = v[6] / gyroLsb;
  a = sqrt(ax * ax + ay * ay + az * az);
  g = sqrt(gx * gx + gy * gy + gz * gz);
  return true;
}

void testOutputs() {
  Serial.println("\n[3] 출력 점검: 아래 순서대로 켜지는지 눈으로 확인");
  struct { int pin; const char* name; } outs[] = {
    {PIN_LED_R, "빨강 LED"}};
  for (auto& o : outs) {
    Serial.printf("    %s 3번 깜빡임...\n", o.name);
    for (int i = 0; i < 3; i++) { digitalWrite(o.pin, HIGH); delay(300); digitalWrite(o.pin, LOW); delay(300); }
  }
  Serial.println("    안 켜지면: LED 방향(긴 다리가 저항 쪽), 220Ω, 짧은 다리가 − 레일인지 확인");
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n===== 스마트 안전모 통합 회로 점검 =====");
  Wire.begin(PIN_SDA, PIN_SCL);
  analogReadResolution(12);
  pinMode(PIN_LED_R, OUTPUT); digitalWrite(PIN_LED_R, LOW);
  GPSSerial.begin(9600, SERIAL_8N1, PIN_GPS_RX, -1);   // 수신만 사용

  scanI2C();
  if (hasMpu) initMpu();
  if (hasMax && hr.begin(Wire, I2C_SPEED_FAST)) { hr.setup(); hr.setPulseAmplitudeRed(0x0A); }
  if (hasTof) { tof.setTimeout(100); if (tof.init()) { tof.setDistanceMode(VL53L1X::Short); tof.startContinuous(50); } else hasTof = false; }

  Serial.println("\n[2] 1-Wire / DHT22");
  temps.begin();
  dsCount = temps.getDeviceCount();
  Serial.printf("    DS18B20 %d개 발견 (2개여야 함) %s\n", dsCount, ok(dsCount == 2));
  if (dsCount < 2) Serial.println("    0개: 4.7kΩ 풀업·GPIO2 확인 / 1개: 안 잡히는 센서 다리 방향 확인");
  dht.begin();

  testOutputs();

  Serial.println("\n[4] 실시간 값 (1초마다). 각 센서를 만지거나 움직여서 값이 변하는지 본다");
  Serial.println("    DS A/B(°C) | DHT(°C,%) | IR | IMU(g,°/s) | 거리(mm) | GSR | MQ-3 | GPS(글자수, 위성, 위도, 경도)");
}

void loop() {
  static uint32_t last = 0;
  while (GPSSerial.available()) gps.encode(GPSSerial.read());   // GPS 문장은 계속 받아 둠

  if (millis() - last < 1000) return;
  last = millis();

  temps.requestTemperatures();                        // 점검용이라 기다려도 됨
  float ta = temps.getTempCByIndex(0), tb = temps.getTempCByIndex(1);
  float t = dht.readTemperature(), h = dht.readHumidity();
  long ir = hasMax ? hr.getIR() : -1;
  float a = 0, g = 0; bool mpuOk = hasMpu && readMpu(a, g);
  int mm = -1;
  if (hasTof && tof.dataReady()) mm = tof.read(false);
  int gsr = analogRead(PIN_GSR), mq = analogRead(PIN_MQ3);

  bool fix = gps.location.isValid();
  Serial.printf("%5.1f/%5.1f | %4.1f,%3.0f | %6ld | %4.2f,%5.1f | %5d | %4d | %4d | %lu, %d, %.6f, %.6f\n",
                ta, tb, t, h, ir, a, g, mm, gsr, mq,
                (unsigned long)gps.charsProcessed(), gps.satellites.isValid() ? (int)gps.satellites.value() : 0,
                fix ? gps.location.lat() : 0.0, fix ? gps.location.lng() : 0.0);

  // 자주 나오는 문제 안내
  if (ta < -100 || tb < -100) Serial.println("   ! DS18B20 읽기 실패");
  if (isnan(t)) Serial.println("   ! DHT22 읽기 실패: DATA GPIO4, 4핀 단품이면 10kΩ 풀업");
  if (hasMax && ir < 50000) Serial.println("   - MAX30102: 피부 접촉 없음 (손가락을 올려 IR이 오르는지 확인)");
  if (hasMpu && !mpuOk) Serial.println("   ! MPU-9250 읽기 실패");
  if (mq >= 4000) Serial.println("   ! MQ-3 값이 최대치: 10kΩ·10kΩ 분배가 빠졌는지 바로 확인 (5V가 들어가면 보드 손상)");
  if (millis() < 90000) Serial.println("   - MQ-3 예열 중 (90초): 값이 내려가며 안정되는 게 정상");
  if (gsr >= 4000) Serial.println("   - GSR 값이 최대치: C3 아날로그 입력은 약 2.5V까지라 넘으면 포화됨");
  if (gsr < 50) Serial.println("   - GSR: 전극을 손가락에 감았는지 확인");
  if (millis() > 5000 && gps.charsProcessed() < 10)
    Serial.println("   ! GPS 글자가 안 들어옴: GPS TX → GPIO3인지, VCC·GND 확인 (GPS RX는 비워 둠)");
  else if (!fix) Serial.println("   - GPS 위성 찾는 중: 창가나 실외로 (처음엔 몇 분 걸림)");
}
