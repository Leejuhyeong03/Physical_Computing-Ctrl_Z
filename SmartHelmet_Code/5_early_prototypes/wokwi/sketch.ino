// 밀폐공간 스마트 안전모 - ESP32 통합 펌웨어
// 1 열탈진/열사병  2 실신/의식저하  3 과호흡/급성스트레스
// 4 알코올  5 착용/턱끈  6 현장위치
//
// SIMULATION 1 : Wokwi 가상 프로토타입 (없는 부품은 가변저항·스위치로 대체)
// SIMULATION 0 : 실물 헬멧 (MAX30102, VL53L1X, NEO-6M, 호흡 고무줄 센서 사용)

#define SIMULATION 1

#include <Wire.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <DHT.h>
#include "helmet_logic.h"

#if !SIMULATION
#include <MAX30105.h>     // SparkFun MAX3010x 라이브러리 (MAX30102 지원)
#include <heartRate.h>
#include <VL53L1X.h>      // Pololu VL53L1X 라이브러리
#include <TinyGPSPlus.h>
#endif

// ---------------- 핀 배치 ----------------
#define PIN_ONEWIRE   4    // DS18B20 x2 (4.7kΩ 풀업)
#define PIN_DHT       13   // DHT22
#define PIN_SDA       21   // I2C: MPU-6500, MAX30102, VL53L1X
#define PIN_SCL       22
#define PIN_GPS_RX    16   // GPS TX -> ESP32 RX2
#define PIN_GPS_TX    17   // ESP32 TX2 -> GPS RX
#define PIN_ALCOHOL   34   // MQ-3 AO (전압분배로 3.3V 이하)
#define PIN_GSR       35   // GSR 모듈 SIG
#define PIN_BREATH    32   // 호흡 고무줄 센서 (10kΩ 전압분배)
#define PIN_STRAP     27   // 헬멧 근접 센서 DO (체결 시 LOW)
#define PIN_SOS       33   // SOS 버튼 (누르면 LOW)
#define PIN_LED_G     18
#define PIN_LED_Y     19
#define PIN_LED_R     5
#define PIN_VIB       26   // 진동모터 (트랜지스터 구동)
#define PIN_BUZZER    25

#if SIMULATION
#define PIN_SIM_HR    36   // 가변저항 -> 심박 40~180 bpm
#define PIN_SIM_WORN  14   // 슬라이드 스위치 -> 착용 (LOW = 착용)
#define PIN_SIM_GPS   23   // 슬라이드 스위치 -> GPS 수신 (LOW = 수신)
#endif

// ---------------- 등록된 밀폐공간 입구 (예시 좌표) ----------------
Site SITES[] = {
  {"MANHOLE_A", 37.504500, 126.957000},
  {"TANK_B",    37.505000, 126.958000},
};

// ---------------- 객체 ----------------
OneWire oneWire(PIN_ONEWIRE);
DallasTemperature temps(&oneWire);
DHT dht(PIN_DHT, DHT22);
HelmetLogic logic;
Inputs in;
Outputs out;

#if !SIMULATION
MAX30105 hrSensor;
VL53L1X tof;
TinyGPSPlus gps;
HardwareSerial GPSSerial(2);
#endif

const uint32_t ALCOHOL_WARMUP_MS = SIMULATION ? 5000 : 60000;  // MQ-3 예열

// ---------------- MPU-6500 / MPU6050 (같은 레지스터) ----------------
const uint8_t MPU_ADDR = 0x68;
float accelLsb = 16384.0f, gyroLsb = 131.0f;   // 실제 설정된 범위에 맞춰 setup에서 갱신

uint8_t mpuReadReg(uint8_t reg) {
  Wire.beginTransmission(MPU_ADDR); Wire.write(reg); Wire.endTransmission(false);
  Wire.requestFrom((int)MPU_ADDR, 1);
  return Wire.read();
}

void mpuInit() {
  Wire.beginTransmission(MPU_ADDR); Wire.write(0x6B); Wire.write(0x00); Wire.endTransmission(); // 깨우기
  Wire.beginTransmission(MPU_ADDR); Wire.write(0x1C); Wire.write(0x10); Wire.endTransmission(); // 가속도 ±8g
  Wire.beginTransmission(MPU_ADDR); Wire.write(0x1B); Wire.write(0x08); Wire.endTransmission(); // 자이로 ±500dps
  // 설정이 실제로 적용됐는지 다시 읽어서 환산 값을 정함 (시뮬레이터 차이 대비)
  const float aTab[] = {16384, 8192, 4096, 2048}, gTab[] = {131, 65.5f, 32.8f, 16.4f};
  accelLsb = aTab[(mpuReadReg(0x1C) >> 3) & 3];
  gyroLsb  = gTab[(mpuReadReg(0x1B) >> 3) & 3];
}

void mpuRead(float& accelG, float& gyroDps) {
  Wire.beginTransmission(MPU_ADDR); Wire.write(0x3B); Wire.endTransmission(false);
  if (Wire.requestFrom((int)MPU_ADDR, 14) != 14) return;
  int16_t v[7];
  for (int i = 0; i < 7; i++) v[i] = (Wire.read() << 8) | Wire.read();
  float ax = v[0] / accelLsb, ay = v[1] / accelLsb, az = v[2] / accelLsb;
  float gx = v[4] / gyroLsb,  gy = v[5] / gyroLsb,  gz = v[6] / gyroLsb;
  accelG = sqrtf(ax * ax + ay * ay + az * az);
  gyroDps = sqrtf(gx * gx + gy * gy + gz * gz);
}

// ---------------- 실물용: 심박 / 호흡 / 착용 / GPS ----------------
#if !SIMULATION
float bpmAvg = 0; long lastBeat = 0; float bpmBuf[4] = {0}; int bpmIdx = 0;

void readHeart() {
  long ir = hrSensor.getIR();
  if (ir < 50000) { bpmAvg = 0; return; }           // 피부 접촉 없음
  if (checkForBeat(ir)) {
    long d = millis() - lastBeat; lastBeat = millis();
    float bpm = 60000.0f / d;
    if (bpm > 30 && bpm < 220) {
      bpmBuf[bpmIdx++ % 4] = bpm;
      bpmAvg = (bpmBuf[0] + bpmBuf[1] + bpmBuf[2] + bpmBuf[3]) / 4;
    }
  }
}

// 호흡: 고무줄 저항 변화 -> 천천히 따라가는 기준선과 비교해 숨 한 번씩 셈
float brFast = 0, brSlow = 0, breathRate = 0; bool brAbove = false; uint32_t lastBreath = 0;

void readBreath() {
  float v = analogRead(PIN_BREATH);
  if (brSlow == 0) brSlow = brFast = v;
  brFast += (v - brFast) * 0.3f;
  brSlow += (v - brSlow) * 0.02f;
  float hyst = 15;
  if (!brAbove && brFast > brSlow + hyst) {
    brAbove = true;
    uint32_t now = millis();
    if (lastBreath && now - lastBreath > 1200) {          // 50회/분 이상은 잡음으로 무시
      float r = 60000.0f / (now - lastBreath);
      breathRate = breathRate == 0 ? r : breathRate * 0.7f + r * 0.3f;
    }
    lastBreath = now;
  } else if (brAbove && brFast < brSlow - hyst) brAbove = false;
  if (millis() - lastBreath > 15000) breathRate = 0;      // 15초간 숨 감지 없음
}
#endif

// ---------------- 1차 알림 (헬멧) ----------------
int buzzerFreq = 0;
void buzz(int f) {
  if (f == buzzerFreq) return;
  if (f) tone(PIN_BUZZER, f); else noTone(PIN_BUZZER);
  buzzerFreq = f;
}

void alertOutput(Level lvl, uint32_t now) {
  bool g = false, y = false, r = false, vib = false; int f = 0;
  switch (lvl) {
    case NORMAL:  g = true; break;
    case CAUTION: y = true; vib = (now % 2000) < 200; break;
    case DANGER:  r = true; vib = (now % 1000) < 500; f = ((now % 600) < 300) ? 2000 : 0; break;
    case EMERGENCY: r = (now % 300) < 150; vib = true; f = 2500; break;
  }
  digitalWrite(PIN_LED_G, g); digitalWrite(PIN_LED_Y, y); digitalWrite(PIN_LED_R, r);
  digitalWrite(PIN_VIB, vib);
  buzz(f);
}

// ---------------- 2차 알림 (관리자 전송) ----------------
// 프로토타입: 시리얼로 JSON 출력. 실물: 이 함수만 MQTT 전송으로 교체.
void sendReport(const char* reason) {
  const char* gpsName[] = {"SEARCHING", "OK", "LOST"};
  Serial.printf("{\"ev\":\"%s\",\"t\":%lu,\"lvl\":\"%s\",\"heat\":\"%s\",\"faint\":\"%s\","
                "\"stress\":\"%s\",\"alcohol\":\"%s\",\"wear\":\"%s\",\"sos\":%s,"
                "\"tCore\":%.2f,\"hi\":%.1f,\"hr\":%.0f,\"br\":%.0f,\"gsr\":%.0f,\"alc\":%d,"
                "\"entry\":\"%s\",\"block\":%u,\"gps\":\"%s\",\"site\":\"%s\","
                "\"lat\":%.6f,\"lng\":%.6f}\n",
                reason, (unsigned long)in.nowMs, levelName(out.overall),
                levelName(out.heat), levelName(out.faint), levelName(out.stress),
                levelName(out.alcohol), levelName(out.wear), out.sos ? "true" : "false",
                out.tCore, out.heatIndex, in.heartBpm, in.breathPerMin, in.gsrRaw, in.alcoholRaw,
                out.entryOk ? "ENTRY_OK" : "ENTRY_BLOCK", out.blockReasons,
                gpsName[out.gps], out.site, out.lastLat, out.lastLng);
}

void printHuman() {
  Serial.printf("[%s] 체온 %.1f°C | 체감 %.1f°C | 심박 %.0f | 호흡 %.0f | 알코올 %d | 착용 %s | 턱끈 %s | GPS %s %s | 진입 %s\n",
                levelName(out.overall), out.tCore, out.heatIndex, in.heartBpm, in.breathPerMin,
                in.alcoholRaw, in.helmetWorn ? "O" : "X", in.strapFastened ? "O" : "X",
                out.gps == GPS_OK ? "OK" : (out.gps == GPS_LOST ? "LOST" : "탐색중"), out.site,
                out.entryOk ? "가능" : "불가");
  if (out.overall == EMERGENCY && (out.faint == EMERGENCY || out.heat == EMERGENCY || out.sos))
    Serial.println("  !! 구조 진입 금지: 공기호흡기 착용 후 진입");
}

// ---------------- setup / loop ----------------
void setup() {
  Serial.begin(115200);
  Wire.begin(PIN_SDA, PIN_SCL);
  analogReadResolution(12);   // 0~4095

  pinMode(PIN_STRAP, INPUT_PULLUP);
  pinMode(PIN_SOS, INPUT_PULLUP);
  pinMode(PIN_LED_G, OUTPUT); pinMode(PIN_LED_Y, OUTPUT); pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_VIB, OUTPUT); pinMode(PIN_BUZZER, OUTPUT);

  temps.begin();
  temps.setWaitForConversion(false);   // 변환을 기다리지 않음 (다른 센서가 멈추지 않게)
  temps.requestTemperatures();
  dht.begin();
  mpuInit();

#if SIMULATION
  pinMode(PIN_SIM_WORN, INPUT_PULLUP);
  pinMode(PIN_SIM_GPS, INPUT_PULLUP);
#else
  if (!hrSensor.begin(Wire, I2C_SPEED_FAST)) Serial.println("MAX30102 없음");
  hrSensor.setup();
  hrSensor.setPulseAmplitudeRed(0x0A);
  tof.setTimeout(100);
  if (!tof.init()) Serial.println("VL53L1X 없음");
  tof.setDistanceMode(VL53L1X::Short);
  tof.startContinuous(100);
  GPSSerial.begin(9600, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);
#endif

  logic.sites = SITES;
  logic.siteCount = sizeof(SITES) / sizeof(SITES[0]);
  in.accelG = 1.0f;
  in.tSkin = in.tTop = 36.5f;
  in.ambientC = 25; in.humidity = 50;
  Serial.println("스마트 안전모 시작");
}

void loop() {
  uint32_t now = millis();
  static uint32_t tImu = 0, tFast = 0, tTemp = 0, tDht = 0, tReport = 0, tHuman = 0;
  static Level lastLevel = NORMAL;
  static bool lastEntry = false;

#if !SIMULATION
  readHeart();                                         // 심박은 최대한 자주 읽어야 박동을 놓치지 않음
  while (GPSSerial.available()) gps.encode(GPSSerial.read());
#endif

  if (now - tImu >= 50) { tImu = now; mpuRead(in.accelG, in.gyroDps); }

  if (now - tFast >= 100) {
    tFast = now;
    in.gsrRaw = analogRead(PIN_GSR);
    in.alcoholRaw = analogRead(PIN_ALCOHOL);
    in.alcoholReady = now >= ALCOHOL_WARMUP_MS;
    in.strapFastened = digitalRead(PIN_STRAP) == LOW;
    in.sosPressed = digitalRead(PIN_SOS) == LOW;
#if SIMULATION
    in.heartBpm = 40 + analogRead(PIN_SIM_HR) * 140.0f / 4095;      // 40~180
    in.breathPerMin = 6 + analogRead(PIN_BREATH) * 34.0f / 4095;    // 6~40
    in.helmetWorn = digitalRead(PIN_SIM_WORN) == LOW;
    in.gpsValid = digitalRead(PIN_SIM_GPS) == LOW;
    in.lat = SITES[0].lat + 0.00003; in.lng = SITES[0].lng;           // 맨홀 A 근처에 서 있다고 가정
#else
    readBreath();
    in.heartBpm = bpmAvg;
    in.breathPerMin = breathRate;
    if (tof.dataReady()) {
      uint16_t mm = tof.read(false);
      in.helmetWorn = mm > 0 && mm < 60;               // 머리까지 6cm 이내면 착용
    }
    in.gpsValid = gps.location.isValid() && gps.location.age() < 2000 && gps.satellites.value() >= 4;
    if (in.gpsValid) { in.lat = gps.location.lat(); in.lng = gps.location.lng(); }
#endif
  }

  if (now - tTemp >= 1000) {                           // 지난번 요청한 결과를 읽고 새로 요청
    tTemp = now;
    float a = temps.getTempCByIndex(0), b = temps.getTempCByIndex(1);
    if (a > -100) in.tSkin = a;
    if (b > -100) in.tTop = b;
    temps.requestTemperatures();
  }

  if (now - tDht >= 2000) {
    tDht = now;
    float t = dht.readTemperature(), h = dht.readHumidity();
    if (!isnan(t)) in.ambientC = t;
    if (!isnan(h)) in.humidity = h;
  }

  in.nowMs = now;
  out = logic.update(in);
  alertOutput(out.overall, now);

  if (out.overall != lastLevel) { sendReport("LEVEL_CHANGE"); printHuman(); lastLevel = out.overall; }
  if (out.entryOk != lastEntry) { sendReport(out.entryOk ? "ENTRY_OK" : "ENTRY_BLOCK"); lastEntry = out.entryOk; }
  if (now - tReport >= 5000) { tReport = now; sendReport("PERIODIC"); }
  if (now - tHuman >= 2000) { tHuman = now; printHuman(); }
}
