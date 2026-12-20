// =====================================================================
//  smart_helmet_vitals.ino - 스마트 안전모 1~7번 항목 판단 (ESP32-C3 Super Mini)
//
//    1. 열탈진     - DS18B20(심부체온 센서)       → 1_2_heat_DS18B20.h
//    2. 열사병     - DS18B20(심부체온 센서)       → 1_2_heat_DS18B20.h
//    3. 심박       - MAX30102(심박 센서)          → 3_heart_rate_MAX30102.h
//    4. 과호흡     - MAX30102(심박 센서)          → 4_hyperventilation_MAX30102.h
//    5. 스트레스   - Grove GSR(피부 전도도 센서)   → 5_stress_GroveGSR.h
//    6. 알코올     - MQ-3(알코올 센서)            → 6_alcohol_MQ3.h
//    7. 착용 여부  - VL53L1X(레이저 거리 센서)     → 7_wear_VL53L1X.h
//    공통: 0_config.h(핀·기준값), 0_common.h, 0_motion_MPU9250.h(움직임)
//
//  보드 설정: ESP32C3 Dev Module, USB CDC On Boot = Enabled, 115200
//  라이브러리: OneWire, DallasTemperature, DHT sensor library,
//              Adafruit Unified Sensor, SparkFun MAX3010x, VL53L1X (Pololu)
//  기준값과 핀은 0_config.h 한 곳에서 바꾼다.
//
//  시리얼 명령: k=1.2   → 심부체온 보정값 k 변경
// =====================================================================

#include <Wire.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <DHT.h>
#include <MAX30105.h>
#include <VL53L1X.h>

#include "0_config.h"
#include "0_common.h"
#include "0_motion_MPU9250.h"
#include "1_2_heat_DS18B20.h"
#include "3_heart_rate_MAX30102.h"
#include "4_hyperventilation_MAX30102.h"
#include "5_stress_GroveGSR.h"
#include "6_alcohol_MQ3.h"
#include "7_wear_VL53L1X.h"

OneWire oneWire(PIN_ONEWIRE);
DallasTemperature temps(&oneWire);
DHT dht(PIN_DHT, DHT22);
MAX30105 ppg;
VL53L1X tof;

CoreTemp coreT;
HeatJudge heat;
HeartRate heart;
Respiration resp;
Motion motion;
Stress stress;
Alcohol alcohol;
Wear wear;

bool hasPpg = false, hasMpu = false, hasTof = false;
float ambC = NAN, rh = NAN, hiC = NAN;

// ---------- 센서 읽기 ----------
void initMpu() {
  Wire.beginTransmission(0x68); Wire.write(0x6B); Wire.write(0); Wire.endTransmission();
  Wire.beginTransmission(0x68); Wire.write(0x1C); Wire.write(0x10); Wire.endTransmission();  // ±8g
  Wire.beginTransmission(0x68); Wire.write(0x1B); Wire.write(0x08); Wire.endTransmission();  // ±500°/s
}
void readMpu(uint32_t now) {
  Wire.beginTransmission(0x68); Wire.write(0x3B); Wire.endTransmission(false);
  if (Wire.requestFrom(0x68, 14) != 14) return;
  int16_t v[7];
  for (int i = 0; i < 7; i++) v[i] = (Wire.read() << 8) | Wire.read();
  float a = sqrt(sq(v[0] / 4096.0) + sq(v[1] / 4096.0) + sq(v[2] / 4096.0));
  float g = sqrt(sq(v[4] / 65.5) + sq(v[5] / 65.5) + sq(v[6] / 65.5));
  motion.update(a, g, now);
}

// MAX30102 FIFO에 쌓인 샘플을 모두 꺼내 심박·호흡 모듈에 전달 (10ms 간격)
void readPpg() {
  static uint32_t t = 0;
  ppg.check();
  while (ppg.available()) {
    long ir = ppg.getFIFOIR();
    ppg.nextSample();
    t += 1000 / FS_HZ;
    heart.addSample(ir, t);
    resp.addSample(ir, heart.contact, t);
  }
}

// ---------- 출력 ----------
void setLed(Level worst, uint32_t now) {
  bool on = worst >= DANGER && (worst == DANGER || (now % 300) < 150);   // 위험 켜짐, 응급 깜빡임
  digitalWrite(PIN_LED_R, on);
}

void report(uint32_t now, HeatResult h, Level hrL, const char* hrWhy, Level rrL, const char* rrWhy, Level stL, const char* stWhy,
            Level alL, const char* alWhy, Level wrL, const char* wrWhy) {
  Serial.printf("[%4lus] ", (unsigned long)(now / 1000));
  // 1·2. 체온
  if (!coreT.valid) Serial.print("체온 ? (DS18B20 확인) ");
  else if (!coreT.stabilized(now)) Serial.printf("A %.2f B %.2f 안정화 %lus ", coreT.a, coreT.b, (unsigned long)(coreT.remainMs(now) / 1000));
  else Serial.printf("심부 %.2f°C(A %.2f B %.2f) ", coreT.core, coreT.a, coreT.b);
  if (!isnan(hiC)) Serial.printf("체감 %.1f ", hiC);
  // 3. 심박
  if (!hasPpg) Serial.print("| 심박 센서 없음 ");
  else if (!heart.contact) Serial.print("| 이마 접촉 없음 ");
  else Serial.printf("| 심박 %3d ", heart.bpm);
  // 4. 호흡
  if (resp.ready) Serial.printf("| 호흡 %2d회/분 ", resp.rpm); else Serial.print("| 호흡 계산 중 ");
  // 5. GSR
  if (!stress.contact) Serial.print("| GSR 전극 확인 ");
  else if (!stress.baselineDone(now)) Serial.printf("| GSR 평소값 측정 중 %lus ", (unsigned long)((STRESS_BASELINE_MS - (now - stress.startMs)) / 1000));
  else Serial.printf("| GSR %.0f(평소 %.0f) 땀반응 %d/분 지수 %.0f ", stress.sc, stress.scBase, stress.scrPerMin, stress.index);
  // 6. 알코올
  if (alcohol.warming(now)) Serial.printf("| MQ-3 예열 %lus ", (unsigned long)(alcohol.warmRemainMs(now) / 1000));
  else if (!alcohol.baselineDone(now)) Serial.print("| MQ-3 평소값 측정 중 ");
  else Serial.printf("| MQ-3 %.0f(평소 %.0f, +%.0f) ", alcohol.value, alcohol.base, alcohol.rise());
  // 7. 착용
  if (hasTof) Serial.printf("| 거리 %dmm %s ", wear.mm, wear.worn ? "착용" : "미착용");
  else Serial.printf("| 거리센서 없음(%s) ", wear.worn ? "접촉 O" : "접촉 X");
  Serial.printf("| %s %lus\n", motion.still ? "정지" : "움직임", (unsigned long)(motion.stillMs(now) / 1000));

  Serial.printf("       1·2 열 %s %s (기준 %.1f°C) | 3 심박 %s %s | 4 호흡 %s %s\n",
                levelName(h.level), h.level ? h.label : "", h.threshold,
                levelName(hrL), hrWhy, levelName(rrL), rrWhy);
  Serial.printf("       5 스트레스 %s %s | 6 알코올 %s %s | 7 착용 %s %s\n",
                levelName(stL), stWhy, levelName(alL), alWhy, levelName(wrL), wrWhy);
}

void handleSerial() {
  if (!Serial.available()) return;
  String s = Serial.readStringUntil('\n'); s.trim();
  if (s.startsWith("k=")) {
    coreT.k = s.substring(2).toFloat();
    Serial.printf(">> k = %.2f 로 변경\n", coreT.k);
  }
}

void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 3000) delay(10);
  Serial.println("\n===== 스마트 안전모 1~7번 판단 =====");

  pinMode(PIN_LED_R, OUTPUT);
  Wire.begin(PIN_SDA, PIN_SCL);
  temps.begin();
  temps.setWaitForConversion(false);       // 온도 변환을 기다리지 않음 (심박 샘플이 끊기지 않게)
  temps.requestTemperatures();
  dht.begin();
  analogReadResolution(12);

  hasPpg = ppg.begin(Wire, I2C_SPEED_FAST);
  if (hasPpg) ppg.setup(0x1F, 4, 2, 400, 411, 4096);   // 밝기, 4개 평균, 빨강+IR, 400Hz → 100Hz
  Wire.beginTransmission(0x68); hasMpu = Wire.endTransmission() == 0;
  if (hasMpu) initMpu();
  Wire.beginTransmission(0x29);
  if (Wire.endTransmission() == 0) {
    tof.setTimeout(100);
    hasTof = tof.init();
    if (hasTof) { tof.setDistanceMode(VL53L1X::Short); tof.startContinuous(100); }
  }
  alcohol.begin(millis());

  Serial.printf("DS18B20 %d개, MAX30102 %s, MPU-9250 %s, VL53L1X %s\n",
                temps.getDeviceCount(), hasPpg ? "OK" : "없음", hasMpu ? "OK" : "없음", hasTof ? "OK" : "없음");
  Serial.println("체온은 붙인 뒤 5분 안정화. 심박·호흡은 이마 접촉 후 30초부터.");
  Serial.println("GSR은 전극을 감고 처음 2분은 편하게 있기 (평소값 측정).");
  Serial.println("MQ-3는 3분 예열 + 30초 평소값 측정 뒤부터 알코올 판단.\n");
}

void loop() {
  uint32_t now = millis();
  static uint32_t tMpu = 0, tSec = 0, tDht = 0, tGsr = 0, tTof = 0;

  if (hasPpg) readPpg();                                   // 계속 (샘플 놓치지 않게)
  if (hasMpu && now - tMpu >= 50) { tMpu = now; readMpu(now); }

  if (now - tGsr >= 1000 / GSR_HZ) {                       // GSR·MQ-3 10Hz
    tGsr = now;
    stress.addSample(analogRead(PIN_GSR), now);
    alcohol.addSample(analogRead(PIN_MQ3), now);
  }
  if (hasTof && now - tTof >= 100 && tof.dataReady()) {     // 거리 10Hz
    tTof = now;
    int mm = tof.read(false);
    wear.update(tof.ranging_data.range_status == 0 ? mm : -1, heart.contact);
  } else if (!hasTof && now - tTof >= 100) { tTof = now; wear.update(-1, heart.contact); }

  if (now - tDht >= 2000) {                                 // DHT22는 2초 간격
    tDht = now;
    ambC = dht.readTemperature(); rh = dht.readHumidity();
    hiC = heatIndexC(ambC, rh);
  }

  if (now - tSec >= 1000) {                                 // 1초마다 판단
    tSec = now;
    coreT.update(temps.getTempCByIndex(0), temps.getTempCByIndex(1), now);
    temps.requestTemperatures();                            // 다음 1초 동안 변환

    float core = coreT.stabilized(now) ? coreT.core : NAN;
    uint32_t still = hasMpu ? motion.stillMs(now) : 0;
    HeatResult h = heat.update(core, hiC, heart.contact ? heart.bpm : 0, still, now);
    const char *hrWhy, *rrWhy;
    Level hrL = heart.judge(now, &hrWhy);
    Level rrL = resp.judge(still, now, &rrWhy);
    const char* stWhy;
    Level stL = stress.judge(heart.contact ? heart.bpm : 0, heart.contact ? heart.rmssd() : 0, still, now, &stWhy);
    const char *alWhy, *wrWhy;
    Level alL = alcohol.judge(now, &alWhy);
    Level wrL = wear.judge(now, &wrWhy);

    Level worst = h.level;
    if (hrL > worst) worst = hrL;
    if (rrL > worst) worst = rrL;
    if (stL > worst) worst = stL;
    if (alL > worst) worst = alL;
    if (wrL > worst) worst = wrL;
    setLed(worst, now);
    report(now, h, hrL, hrWhy, rrL, rrWhy, stL, stWhy, alL, alWhy, wrL, wrWhy);
  }
  handleSerial();
}
