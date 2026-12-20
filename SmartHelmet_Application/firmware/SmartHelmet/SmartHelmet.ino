// ============================================================
//  스마트 안전모 펌웨어 — ESP32-C3 Super Mini
//
//  보드:  Arduino IDE → 보드 "Nologo ESP32C3 Super Mini" (또는 ESP32C3 Dev Module)
//         Tools → USB CDC On Boot: Enabled   (GPIO20/21을 센서에 쓰므로 필수)
//  라이브러리 (Library Manager):
//         OneWire, DallasTemperature, DHT sensor library, Adafruit Unified Sensor,
//         SparkFun MAX3010x Pulse and Proximity Sensor Library, VL53L1X (Pololu), TinyGPSPlus
//
//  구조: 헬멧이 직접 판단해서 LED·부저·진동을 낸다 (폰이 없어도 동작).
//        판단 결과와 센서 값을 1초마다 BLE로 관리자 앱에 보낸다.
// ============================================================
#include <Wire.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <DHT.h>
#include <MAX30105.h>
#include <heartRate.h>
#include <VL53L1X.h>
#include <TinyGPSPlus.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLE2902.h>
#include <math.h>
#include <Preferences.h>

#include "Config.h"
#include "Protocol.h"

// ============================================================
//  센서 객체
// ============================================================
OneWire oneWire(PIN_ONEWIRE);
DallasTemperature ds(&oneWire);
DHT dht(PIN_DHT, DHT22);
MAX30105 ppg;
VL53L1X tof;

bool ppgOk = false, tofOk = false, imuOk = false;
char i2cFound[64] = "";   // 부팅 때 I2C 버스에서 찾은 주소들
uint8_t MPU_ADDR = 0x68;   // MPU-9250/6500. AD0가 HIGH면 0x69
TinyGPSPlus gps;
HardwareSerial GPSSerial(1);
uint32_t gpsLastChars = 0, gpsLastDataMs = 0;
bool gpsEcho = false;   // 시리얼에 'g' → GPS 원문(NMEA)을 그대로 출력 (진단용)

// ============================================================
//  측정값
// ============================================================
DeviceAddress dsAddr[2];
uint8_t dsCount = 0;
float skinTemp = NAN, outerTemp = NAN, coreTemp = NAN;
float ambientTemp = NAN, humidity = NAN, heatIndex = NAN;

// 심박
uint8_t hrRates[4];
uint8_t hrRateIdx = 0, hrRateCount = 0;
uint32_t lastBeatMs = 0;
int heartRate = 0;
bool hrValid = false;
bool ppgContact = false;
float irLow = 0;            // 호흡 추정용 저역통과 IR

// 호흡 (MAX30102 신호로 추정)
struct BreathCounter {
  float fast = 0, slow = 0, amp = 0, minAmp;
  bool init = false, high = false;
  uint32_t t[12] = {0};
  uint8_t n = 0;
  explicit BreathCounter(float minAmplitude) : minAmp(minAmplitude) {}
  void reset() { init = false; high = false; n = 0; amp = 0; }
  // 20Hz로 호출
  void add(float x, uint32_t now) {
    if (!init) { fast = slow = x; init = true; return; }
    fast += 0.25f * (x - fast);   // 잡음 제거
    slow += 0.01f * (x - slow);   // 약 5초 기준선
    float d = fast - slow;
    amp += 0.02f * (fabsf(d) - amp);
    float hyst = fmaxf(amp * 0.5f, minAmp);
    if (!high && d > hyst) {
      high = true;
      if (n < 12) n++;
      for (int i = n - 1; i > 0; i--) t[i] = t[i - 1];
      t[0] = now;                 // 들숨 한 번
    } else if (high && d < -hyst) {
      high = false;
    }
  }
  // 최근 30초 들숨 간격으로 회/분 계산, 모르면 -1
  int rate(uint32_t now) const {
    if (n < 3 || now - t[0] > 10000) return -1;
    uint8_t k = 1;
    while (k < n && now - t[k] <= 30000) k++;
    if (k < 3) return -1;
    float span = (float)(t[0] - t[k - 1]);
    int r = (int)lroundf(60000.0f * (k - 1) / span);
    return (r >= 4 && r <= RESP_MAX_VALID) ? r : -1;   // 이 범위 밖은 잡음으로 본다
  }
};
BreathCounter ppgBreath(80.0f);    // IR 단위
int respRate = -1;

// GSR
float gsrFast = 0, gsrSlow = 0;
bool gsrInit = false;
int gsrScore = 0, stressScore = 0;
int gsrRaw = 0;
bool gsrContact = false;

// 알코올
float mq3Avg = 0;
uint32_t alcoholSince = 0;

// 착용
uint16_t distanceMm = INVALID_U16;
uint8_t wearOnCnt = 0, wearOffCnt = 0;
bool worn = false;

// 움직임
float accMean = 1.0f, accDev = 0;
bool moving = false;
uint32_t stillSince = 0;

// ============================================================
//  판단 상태
// ============================================================
uint8_t level = LV_NORMAL, prevLevel = LV_NORMAL;
uint16_t causes = 0;
uint32_t hrHighSince = 0;           // 심박 120+ 시작 시각 (열탈진)
uint32_t hrCautionSince = 0, hrDangerSince = 0;
uint32_t hyperCautionSince = 0, hyperDangerSince = 0;
uint32_t stressCautionSince = 0, stressDangerSince = 0;
uint32_t lastHrValidMs = 0;         // 마지막으로 심박이 잡힌 시각 (심박 소실 판단)
uint8_t hrHist[20] = {0};           // 최근 20초 심박 (1초 간격, 0 = 없음) → 급감 판단
uint8_t hrHistIdx = 0;
char deviceName[24];

bool sosLatched = false, noResponseLatched = false;
bool waitingResponse = false;
uint32_t responseDeadline = 0;
bool dangerEpisodeHandled = false;  // 이번 위험 상황에 이미 응답 요청을 했는지
bool managerAck = false;

// 출력 패턴
uint32_t beepUntil = 0, vibeUntil = 0;
uint32_t callStart = 0;
bool calling = false;

// 버튼
bool btnDown = false, btnLongFired = false;
uint32_t btnSince = 0;

// BLE
BLECharacteristic *vitalsChar = nullptr;
volatile bool bleConnected = false;
volatile int pendingCmd = -1;
uint8_t seq = 0;

// ============================================================
//  BLE
// ============================================================
class ServerCB : public BLEServerCallbacks {
  void onConnect(BLEServer *s) override { bleConnected = true; }
  void onDisconnect(BLEServer *s) override {
    bleConnected = false;
    BLEDevice::startAdvertising();   // 끊기면 다시 광고 → 앱이 자동 재연결
  }
};

class CommandCB : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *c) override {
    String v = c->getValue();
    if (v.length() >= 1) pendingCmd = (uint8_t)v[0];   // 실제 처리는 loop()에서
  }
};

void setupBLE() {
  snprintf(deviceName, sizeof(deviceName), HELMET_NAME_PREFIX "%02d", HELMET_ID);
  BLEDevice::init(deviceName);
  BLEDevice::setMTU(185);
  BLEServer *server = BLEDevice::createServer();
  server->setCallbacks(new ServerCB());
  BLEService *svc = server->createService(HELMET_SERVICE_UUID);

  vitalsChar = svc->createCharacteristic(
      VITALS_CHAR_UUID, BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY);
  vitalsChar->addDescriptor(new BLE2902());

  BLECharacteristic *cmdChar = svc->createCharacteristic(
      COMMAND_CHAR_UUID, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  cmdChar->setCallbacks(new CommandCB());

  svc->start();
  BLEAdvertising *adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(HELMET_SERVICE_UUID);
  adv->setScanResponse(true);
  BLEDevice::startAdvertising();
}

// ============================================================
//  센서 초기화
// ============================================================
void mpuWrite(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(reg);
  Wire.write(val);
  Wire.endTransmission();
}

bool setupIMU() {
  Wire.beginTransmission(0x68);
  if (Wire.endTransmission() == 0) MPU_ADDR = 0x68;
  else {
    Wire.beginTransmission(0x69);
    if (Wire.endTransmission() != 0) return false;
    MPU_ADDR = 0x69;
  }
  mpuWrite(0x6B, 0x00);  // 깨우기
  delay(10);
  mpuWrite(0x1C, 0x00);  // 가속도 ±2g
  mpuWrite(0x1A, 0x03);  // 저역필터 ~41Hz
  return true;
}

bool sameAddr(const uint8_t *a, const uint8_t *b) {
  for (int i = 0; i < 8; i++) if (a[i] != b[i]) return false;
  return true;
}

void setupDS18B20() {
  ds.begin();
  dsCount = 0;
  for (uint8_t i = 0; i < ds.getDeviceCount() && dsCount < 2; i++) {
    if (ds.getAddress(dsAddr[dsCount], i)) {
      ds.setResolution(dsAddr[dsCount], 12);
      Serial.printf("DS18B20 #%u 주소: {", dsCount);
      for (int b = 0; b < 8; b++) Serial.printf("0x%02X%s", dsAddr[dsCount][b], b < 7 ? ", " : "}\n");
      dsCount++;
    }
  }
  // 설정된 피부쪽 주소가 있으면 그걸 0번으로
  static const uint8_t zero[8] = {0};
  if (dsCount == 2 && !sameAddr(SKIN_PROBE_ADDR, zero) && sameAddr(dsAddr[1], SKIN_PROBE_ADDR)) {
    DeviceAddress tmp;
    memcpy(tmp, dsAddr[0], 8);
    memcpy(dsAddr[0], dsAddr[1], 8);
    memcpy(dsAddr[1], tmp, 8);
  }
  ds.setWaitForConversion(false);
  ds.requestTemperatures();
  Serial.printf("DS18B20 %u개 발견\n", dsCount);
}

// ============================================================
//  센서 읽기
// ============================================================
void pollPPG(uint32_t now) {
  if (!ppgOk) return;
  ppg.check();
  while (ppg.available()) {
    uint32_t ir = ppg.getFIFOIR();
    ppg.nextSample();
    ppgContact = ir >= IR_CONTACT_MIN;
    if (!ppgContact) { hrRateCount = 0; irLow = ir; continue; }
    irLow += 0.05f * ((float)ir - irLow);   // 심박 성분을 줄인 느린 신호 → 호흡 추정
    if (checkForBeat(ir)) {
      uint32_t delta = now - lastBeatMs;
      lastBeatMs = now;
      float bpm = 60000.0f / delta;
      if (bpm > 40 && bpm < 200) {
        hrRates[hrRateIdx] = (uint8_t)bpm;
        hrRateIdx = (hrRateIdx + 1) % 4;
        if (hrRateCount < 4) hrRateCount++;
        int sum = 0;
        for (int i = 0; i < hrRateCount; i++) sum += hrRates[i];
        heartRate = sum / hrRateCount;
      }
    }
  }
  hrValid = ppgContact && hrRateCount >= 2 && (now - lastBeatMs) < 5000;
}

// ---- 자세 (기준 자세 보정 + 기울기 + 쓰러짐) ----
Preferences prefs;
float gx = 0, gy = 0, gz = 1;          // 저역통과한 중력 방향 (g)
float baseX = 0, baseY = 0, baseZ = 1; // 기준 자세의 중력 방향 (단위벡터)
bool calibrated = false;
float tiltDeg = NAN;
uint32_t lastUprightMs = 0, lastImpactMs = 0, fallAt = 0;
bool fallDetected = false;
bool vibeActive = false;               // 진동 중에는 움직임 판단을 멈춤
volatile bool calibRequested = false;
uint32_t calibStart = 0;
bool calibInProgress = false;
bool prevWornForCalib = false;
uint32_t wornSince = 0;

void loadCalibration() {
  prefs.begin("helmet", true);
  calibrated = prefs.getBool("cal", false);
  baseX = prefs.getFloat("bx", 0); baseY = prefs.getFloat("by", 0); baseZ = prefs.getFloat("bz", 1);
  prefs.end();
  Serial.printf("기준 자세: %s (%.2f, %.2f, %.2f)\n", calibrated ? "저장됨" : "없음", baseX, baseY, baseZ);
}

bool saveCalibration(const char *why) {
  float n = sqrtf(gx * gx + gy * gy + gz * gz);
  if (n < 0.7f || n > 1.3f) { Serial.println("보정 실패: 가속도가 1g가 아님 (움직이는 중?)"); return false; }
  baseX = gx / n; baseY = gy / n; baseZ = gz / n;
  calibrated = true;
  prefs.begin("helmet", false);
  prefs.putBool("cal", true); prefs.putFloat("bx", baseX); prefs.putFloat("by", baseY); prefs.putFloat("bz", baseZ);
  prefs.end();
  fallDetected = false;
  Serial.printf("기준 자세 저장 (%s): (%.2f, %.2f, %.2f)\n", why, baseX, baseY, baseZ);
  return true;
}

float angleFromBase() {
  float n = sqrtf(gx * gx + gy * gy + gz * gz);
  if (n < 0.3f) return NAN;
  float d = (gx * baseX + gy * baseY + gz * baseZ) / n;
  d = constrain(d, -1.0f, 1.0f);
  return acosf(d) * 57.2958f;
}

void imuTask(uint32_t now) {   // 50Hz
  if (!imuOk) { moving = true; stillSince = now; return; }   // IMU가 없으면 탈진·실신 판단 안 함
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x3B);
  if (Wire.endTransmission(false) != 0) return;
  if (Wire.requestFrom(MPU_ADDR, (uint8_t)6) != 6) return;
  int16_t ax = (Wire.read() << 8) | Wire.read();
  int16_t ay = (Wire.read() << 8) | Wire.read();
  int16_t az = (Wire.read() << 8) | Wire.read();
  float fx = ax / 16384.0f, fy = ay / 16384.0f, fz = az / 16384.0f;
  float mag = sqrtf(fx * fx + fy * fy + fz * fz);

  // 중력 방향 (약 0.2초 저역통과). 첫 측정값에서 바로 시작해야 부팅 직후 "급격한 기울어짐"으로 오인하지 않는다.
  static bool gInit = false;
  if (!gInit) { gx = fx; gy = fy; gz = fz; gInit = true; }
  gx += 0.1f * (fx - gx); gy += 0.1f * (fy - gy); gz += 0.1f * (fz - gz);

  if (mag > FALL_IMPACT_G) lastImpactMs = now;

  // 움직임: 진동모터가 도는 동안은 판단을 멈춘다 (진동을 움직임으로 오인하지 않게)
  if (!vibeActive) {
    accMean += 0.02f * (mag - accMean);
    accDev += 0.05f * (fabsf(mag - accMean) - accDev);
    if (!moving && accDev > MOVE_ON_G) moving = true;
    else if (moving && accDev < MOVE_OFF_G) moving = false;
  }
  if (moving) stillSince = now;

  // 기울기·쓰러짐
  tiltDeg = calibrated ? angleFromBase() : NAN;
  if (!isnan(tiltDeg)) {
    if (tiltDeg < TILT_UPRIGHT_DEG) {
      lastUprightMs = now;
      fallDetected = false;          // 다시 일어남
    } else if (tiltDeg > TILT_LYING_DEG && !fallDetected) {
      bool fast = lastUprightMs && now - lastUprightMs < FALL_FAST_MS;   // 부팅 후 한 번도 똑바로 선 적 없으면 아님
      bool impact = lastImpactMs && now - lastImpactMs < 3000;
      if (fast || impact) { fallDetected = true; fallAt = now; Serial.printf("쓰러짐 감지 (%s)\n", impact ? "충격" : "급격한 기울어짐"); }
    }
  }

  // 보정 요청 처리: 가만히 3초 유지되면 저장
  if (calibRequested) { calibRequested = false; calibInProgress = true; calibStart = now; Serial.println("보정 시작: 똑바로 서서 3초 동안 가만히..."); }
  if (calibInProgress) {
    if (moving) calibStart = now;
    else if (now - calibStart >= CALIB_STILL_MS) { calibInProgress = false; saveCalibration("수동"); }
  }
}

/// 착용할 때마다 기준 자세를 조금씩 맞춘다 (저장된 기준과 크게 다르면 건드리지 않음)
void autoCalibrate(uint32_t now, bool wornNow) {
  if (wornNow && !prevWornForCalib) wornSince = now;
  prevWornForCalib = wornNow;
  if (!imuOk || !wornNow || calibInProgress || moving) return;
  static uint32_t lastAuto = 0;
  if (now - wornSince < 5000 || now - stillSince < CALIB_STILL_MS || now - lastAuto < 60000) return;
  if (!calibrated) { if (saveCalibration("첫 착용 자동")) lastAuto = now; return; }
  float a = angleFromBase();
  if (!isnan(a) && a < AUTO_CALIB_MAX_DEG && a > 3) { saveCalibration("착용 자동"); lastAuto = now; }
  else lastAuto = now;
}

void adcTask(uint32_t now) {   // 20Hz
  // 호흡 밴드: 빠지면 2.2kΩ 때문에 0 근처
  // 호흡: 현재 배선엔 가슴 밴드가 없으므로 MAX30102 신호로 추정
  if (ppgContact) ppgBreath.add(irLow, now);
  else ppgBreath.reset();
  respRate = ppgContact ? ppgBreath.rate(now) : -1;

  // GSR: 땀이 나면 값이 내려간다 → 4095 − raw 를 피부전도로 본다
  gsrRaw = analogRead(PIN_GSR);
  float cond = 4095.0f - gsrRaw;
  if (!gsrInit) { gsrFast = gsrSlow = cond; gsrInit = true; }
  gsrFast += 0.025f * (cond - gsrFast);          // 약 2초
  gsrSlow += (1.0f / 2400.0f) * (cond - gsrSlow); // 약 2분
  gsrContact = gsrSlow >= GSR_CONTACT_MIN;        // 피부에 안 닿으면 전도가 거의 0
  if (gsrContact) {
    float rise = (gsrFast - gsrSlow) / gsrSlow;
    gsrScore = constrain((int)(rise / GSR_RISE_FULL * 100.0f), 0, 100);
  } else {
    gsrScore = 0;
  }

  // MQ-3
  mq3Avg += 0.1f * (analogRead(PIN_MQ3) - mq3Avg);
}

uint32_t tofReads = 0;      // 진단용: 측정 횟수
uint16_t tofLastRaw = 0;    // 진단용: 마지막 원시 거리
uint8_t tofLastStatus = 0;  // 진단용: 마지막 상태 코드 (0 = 정상)

void tofTask() {
  if (!tofOk || !tof.dataReady()) return;
  static uint8_t invalidCnt = 0;
  uint16_t mm = tof.read(false);
  tofReads++;
  tofLastRaw = mm;
  tofLastStatus = tof.ranging_data.range_status;
  if (tof.ranging_data.range_status != VL53L1X::RangeValid) {
    // 앞에 아무것도 없으면 측정 실패가 계속된다 → 20번(2초) 연속이면 멀리 있는 것으로 본다
    if (++invalidCnt < 20) return;
    invalidCnt = 20;
    mm = 4000;
  } else {
    invalidCnt = 0;
  }
  distanceMm = mm;
  if (mm < WEAR_ON_MM) { wearOffCnt = 0; if (wearOnCnt < WEAR_COUNT) wearOnCnt++; }
  else if (mm > WEAR_OFF_MM) { wearOnCnt = 0; if (wearOffCnt < WEAR_COUNT) wearOffCnt++; }
  if (wearOnCnt >= WEAR_COUNT) worn = true;
  if (wearOffCnt >= WEAR_COUNT) worn = false;
  // 그 사이 거리는 이전 상태 유지 (히스테리시스)
}

void dsTask() {   // 1초
  if (dsCount == 0) { skinTemp = outerTemp = coreTemp = NAN; return; }
  float t0 = ds.getTempC(dsAddr[0]);
  float t1 = dsCount > 1 ? ds.getTempC(dsAddr[1]) : DEVICE_DISCONNECTED_C;
  ds.requestTemperatures();   // 다음 1초를 위한 변환 시작
  bool v0 = t0 > -50 && t0 < 85, v1 = t1 > -50 && t1 < 85;
  static const uint8_t zero[8] = {0};
  bool fixed = !sameAddr(SKIN_PROBE_ADDR, zero);
  if (v0 && v1) {
    if (fixed) { skinTemp = t0; outerTemp = t1; }
    else { skinTemp = fmaxf(t0, t1); outerTemp = fminf(t0, t1); }  // 더 따뜻한 쪽이 피부
    coreTemp = skinTemp + CORE_K * (skinTemp - outerTemp) + CORE_OFFSET;
  } else if (v0 || v1) {
    skinTemp = v0 ? t0 : t1;
    outerTemp = NAN;
    coreTemp = skinTemp + SINGLE_PROBE_OFFSET;
  } else {
    skinTemp = outerTemp = coreTemp = NAN;
  }
}

void dhtTask() {   // 2초
  float t = dht.readTemperature();
  float h = dht.readHumidity();
  if (!isnan(t) && !isnan(h)) {
    ambientTemp = t;
    humidity = h;
    heatIndex = dht.computeHeatIndex(t, h, false);
  }
}

// ============================================================
//  판단
// ============================================================
void startResponseRequest(uint32_t now) {
  waitingResponse = true;
  responseDeadline = now + RESPONSE_TIMEOUT_MS;
}

/// cond 가 ms 동안 계속 참이면 true
bool held(bool cond, uint32_t &since, uint32_t now, uint32_t ms) {
  if (!cond) { since = 0; return false; }
  if (!since) since = now;
  return now - since >= ms;
}

void evaluate(uint32_t now) {
  uint16_t c = 0;
  bool mq3Ready = now > MQ3_WARMUP_MS;

  // 심박 기록 (소실·급감 판단용)
  if (hrValid) lastHrValidMs = now;
  hrHist[hrHistIdx] = hrValid ? (uint8_t)constrain(heartRate, 0, 254) : 0;
  hrHistIdx = (hrHistIdx + 1) % 20;

  // ---- 7) 착용 여부 ----
  bool wornNow = tofOk ? worn : true;   // 거리 센서가 없으면 착용으로 본다
  if (!wornNow) c |= CAUSE_NOT_WORN;

  // ---- 6) 알코올 ----
  if (mq3Ready && mq3Avg > MQ3_THRESHOLD) {
    if (alcoholSince == 0) alcoholSince = now;
    if (now - alcoholSince >= MQ3_HOLD_MS) c |= CAUSE_ALCOHOL;
  } else {
    alcoholSince = 0;
  }

  // ---- 생체 신호 판단: 착용 중일 때만 ----
  if (wornNow) {
    // 1) 열탈진: 체온 주의 또는 심박 120+ 60초 → 주의, 둘 다 → 위험
    float th = (!isnan(heatIndex) && heatIndex >= HEAT_INDEX_HOT) ? HEAT_TEMP_CAUTION_HOT : HEAT_TEMP_CAUTION;
    bool coreHigh = !isnan(coreTemp) && coreTemp >= th;
    bool hrHighLong = held(hrValid && heartRate >= HEAT_HR_HIGH, hrHighSince, now, HEAT_HR_HOLD_MS);
    if (coreHigh || hrHighLong) c |= CAUSE_HEAT_EXH_CAUTION;
    if (coreHigh && hrHighLong) c |= CAUSE_HEAT_EXH_DANGER;

    // 2) 열사병: 39.0 이상
    if (!isnan(coreTemp) && coreTemp >= HEAT_TEMP_DANGER) c |= CAUSE_HEATSTROKE;

    // 8) 의식 저하 (열): 체온 주의 이상인데 20초 무동작, 또는 심박이 갑자기 안 잡히거나 크게 떨어짐
    if (coreHigh) {
      if (imuOk && now - stillSince >= EXHAUSTION_STILL_MS) c |= CAUSE_LOW_CONSCIOUS;
      bool hrLost = ppgContact && !hrValid && lastHrValidMs && now - lastHrValidMs >= HR_LOST_MS;
      uint8_t recentMax = 0;
      for (uint8_t v : hrHist) recentMax = max(recentMax, v);
      bool hrDrop = hrValid && recentMax && recentMax - heartRate >= HR_DROP_BPM;
      if (hrLost || hrDrop) c |= CAUSE_LOW_CONSCIOUS;
    }

    // 3) 심박 (2안)
    if (held(hrValid && heartRate > HR_CAUTION, hrCautionSince, now, HOLD_MS)) c |= CAUSE_HR_CAUTION;
    if (held(hrValid && heartRate > HR_DANGER, hrDangerSince, now, HOLD_MS)) c |= CAUSE_HR_DANGER;

    // 4) 과호흡 (2안): 몸을 움직이는 중이면 판단하지 않음 (운동으로 숨이 찬 것과 구분)
    bool respOk = respRate >= 0 && !moving;
    if (held(respOk && respRate > RESP_CAUTION, hyperCautionSince, now, HOLD_MS)) c |= CAUSE_HYPER_CAUTION;
    if (held(respOk && respRate > RESP_DANGER, hyperDangerSince, now, HOLD_MS)) c |= CAUSE_HYPER_DANGER;

    // 5) 스트레스: GSR 60% + 심박 40%
    int hrScore = hrValid ? constrain((heartRate - HR_SCORE_REST) * 100 / (HR_SCORE_MAX - HR_SCORE_REST), 0, 100) : 0;
    stressScore = hrValid ? (gsrScore * 60 + hrScore * 40) / 100 : gsrScore;
    if (held(stressScore >= STRESS_CAUTION, stressCautionSince, now, HOLD_MS)) c |= CAUSE_STRESS_CAUTION;
    if (held(stressScore >= STRESS_DANGER, stressDangerSince, now, HOLD_MS)) c |= CAUSE_STRESS_DANGER;
  } else {
    hrHighSince = hrCautionSince = hrDangerSince = 0;
    hyperCautionSince = hyperDangerSince = 0;
    stressCautionSince = stressDangerSince = 0;
    stressScore = 0;
  }

  // ---- 8) 실신 (착용 중, 기준 자세가 있을 때) ----
  if (wornNow && calibrated && imuOk && !isnan(tiltDeg) && tiltDeg > TILT_LYING_DEG) {
    uint32_t stillFor = now - stillSince;
    if (fallDetected && now - fallAt >= SYNCOPE_STILL_MS && stillFor >= SYNCOPE_STILL_MS) c |= CAUSE_SYNCOPE;
    else if (!fallDetected && stillFor >= SLUMP_STILL_MS) c |= CAUSE_LOW_CONSCIOUS;   // 천천히 기울어 늘어짐
  }
  autoCalibrate(now, wornNow);

  // ---- 위험 상황이면 작업자에게 버튼 응답 요청 ----
  const uint16_t HEALTH_DANGER = CAUSE_HEAT_EXH_DANGER | CAUSE_HEATSTROKE | CAUSE_HR_DANGER | CAUSE_HYPER_DANGER |
                                 CAUSE_STRESS_DANGER | CAUSE_SYNCOPE | CAUSE_LOW_CONSCIOUS;
  bool healthDanger = c & HEALTH_DANGER;
  if (healthDanger && !dangerEpisodeHandled && !waitingResponse) {
    dangerEpisodeHandled = true;
    startResponseRequest(now);
  }
  if (!healthDanger) dangerEpisodeHandled = false;
  if (waitingResponse && (int32_t)(now - responseDeadline) >= 0) {
    waitingResponse = false;
    noResponseLatched = true;   // 30초 무응답 → 비상, 관리자가 해제할 때까지 유지
  }

  if (sosLatched) c |= CAUSE_SOS;
  if (noResponseLatched) c |= CAUSE_NO_RESPONSE;

  // ---- 가장 높은 단계 하나 ----
  uint8_t lv = LV_NORMAL;
  if (c & (CAUSE_HEAT_EXH_CAUTION | CAUSE_HR_CAUTION | CAUSE_HYPER_CAUTION | CAUSE_STRESS_CAUTION | CAUSE_NOT_WORN))
    lv = LV_CAUTION;
  if (c & (CAUSE_HEAT_EXH_DANGER | CAUSE_HEATSTROKE | CAUSE_HR_DANGER | CAUSE_HYPER_DANGER | CAUSE_STRESS_DANGER |
           CAUSE_ALCOHOL))
    lv = LV_DANGER;
  if (c & (CAUSE_SYNCOPE | CAUSE_LOW_CONSCIOUS | CAUSE_SOS | CAUSE_NO_RESPONSE)) lv = LV_EMERGENCY;

  causes = c;
  level = lv;
  if (level > prevLevel) {
    managerAck = false;                 // 더 심해지면 관리자 확인도 새로 받아야 한다
    beepUntil = now + 150;              // 단계가 오를 때 짧게 알림
    vibeUntil = now + 400;
  }
  if (level == LV_NORMAL) managerAck = false;
}

// ============================================================
//  입력 / 명령
// ============================================================
void onShortPress(uint32_t now) {
  // 작업자 "괜찮아요" 응답
  waitingResponse = false;
  calling = false;
  noResponseLatched = false;
  beepUntil = now + 60;
}

void onLongPress(uint32_t now) {
  sosLatched = true;
  waitingResponse = false;
  Serial.println("SOS!");
}

void buttonTask(uint32_t now) {
  bool pressed = digitalRead(PIN_BUTTON) == LOW;
  if (pressed && !btnDown) { btnDown = true; btnLongFired = false; btnSince = now; }
  else if (pressed && btnDown && !btnLongFired && now - btnSince >= SOS_HOLD_MS) { btnLongFired = true; onLongPress(now); }
  else if (!pressed && btnDown) {
    btnDown = false;
    if (!btnLongFired && now - btnSince >= 30) onShortPress(now);   // 30ms 디바운스
  }
}

void handleCommand(uint8_t cmd, uint32_t now) {
  switch (cmd) {
    case CMD_ACK:
      managerAck = true;
      Serial.println("관리자 확인");
      break;
    case CMD_CALL:
      calling = true;
      callStart = now;
      startResponseRequest(now);
      Serial.println("관리자 호출");
      break;
    case CMD_CALIBRATE:
      calibRequested = true;
      Serial.println("관리자 보정 요청");
      break;
    case CMD_CLEAR:
      sosLatched = false;
      noResponseLatched = false;
      waitingResponse = false;
      calling = false;
      Serial.println("관리자 해제");
      break;
  }
}

// ============================================================
//  출력 (LED·부저·진동)
// ============================================================
inline bool blink(uint32_t now, uint16_t on, uint16_t period) { return (now % period) < on; }

void outputTask(uint32_t now) {
  bool g = false, y = false, r = false, buzz = false, vibe = false;
  bool warming = now < MQ3_WARMUP_MS;

  switch (level) {
    case LV_NORMAL:    g = warming ? blink(now, 500, 2000) : true; break;   // 예열 중 초록 깜빡
    case LV_CAUTION:   y = true; if (PIN_LED_YELLOW < 0) r = blink(now, 100, 2000); break;  // 노랑이 없으면 빨강 2초마다 짧게
    case LV_DANGER:    r = true; buzz = !managerAck && blink(now, 200, 1000); break;
    case LV_EMERGENCY: r = blink(now, 125, 250); buzz = !managerAck && blink(now, 100, 200); break;
  }
  if (waitingResponse) vibe = blink(now, 500, 1000);      // 응답 요청: 진동 on/off
  if (calling) {
    uint32_t t = now - callStart;
    if (t < 2100) { bool on = (t % 700) < 400; vibe |= on; buzz |= on; }
    else calling = false;
  }
  if (now < beepUntil) buzz = true;
  if (now < vibeUntil) vibe = true;

  if (PIN_LED_GREEN >= 0)  digitalWrite(PIN_LED_GREEN, g);
  if (PIN_LED_YELLOW >= 0) digitalWrite(PIN_LED_YELLOW, y);
  digitalWrite(PIN_LED_RED, r);
  digitalWrite(PIN_BUZZER, buzz);
  digitalWrite(PIN_VIBE, vibe);
  vibeActive = vibe;
}

// ============================================================
//  BLE 전송
// ============================================================
int16_t toI16(float v) { return isnan(v) ? INVALID_I16 : (int16_t)lroundf(v * 100.0f); }

void sendVitals(uint32_t now) {
  VitalsPacket p;
  p.version = PROTOCOL_VERSION;
  p.seq = seq++;
  p.level = level;
  p.flags = 0;
  if (tofOk ? worn : true)      p.flags |= FLAG_WORN;
  if (moving)                   p.flags |= FLAG_MOVING;
  if (now > MQ3_WARMUP_MS)      p.flags |= FLAG_MQ3_READY;
  if (hrValid)                  p.flags |= FLAG_HR_VALID;
  if (waitingResponse)          p.flags |= FLAG_WAIT_RESPONSE;
  if (managerAck)               p.flags |= FLAG_MANAGER_ACK;
  p.causes = causes;
  p.skinTemp = toI16(skinTemp);
  p.outerTemp = toI16(outerTemp);
  p.coreTemp = toI16(coreTemp);
  p.ambientTemp = toI16(ambientTemp);
  p.heatIndex = toI16(heatIndex);
  p.humidity = isnan(humidity) ? INVALID_U16 : (uint16_t)lroundf(humidity * 10.0f);
  p.heartRate = hrValid ? (uint8_t)constrain(heartRate, 0, 254) : INVALID_U8;
  p.respRate = respRate >= 0 ? (uint8_t)constrain(respRate, 0, 254) : INVALID_U8;
  p.stressScore = (uint8_t)stressScore;
  p.gsrScore = (uint8_t)gsrScore;
  p.alcoholRaw = (uint16_t)mq3Avg;
  p.distanceMm = distanceMm;
  p.responseLeft = waitingResponse ? (uint16_t)((responseDeadline - now + 999) / 1000) : 0;
  p.uptimeS = now / 1000;
  bool fix = gps.location.isValid() && gps.location.age() < 10000;
  // 개인정보 보호: 좌표는 위험·비상 경보일 때만 보낸다. 평소엔 0 (GPS 상태·위성 수만 보냄).
  // 경보 중엔 위치가 오래됐어도(실내로 쓰러짐 등) 마지막 위치를 보낸다 → 앱이 fixAgeS로 "n초 전 위치" 표시.
  bool shareLoc = level >= LV_DANGER && gps.location.isValid();
  p.latE7 = shareLoc ? (int32_t)llround(gps.location.lat() * 1e7) : 0;
  p.lonE7 = shareLoc ? (int32_t)llround(gps.location.lng() * 1e7) : 0;
  p.satellites = gps.satellites.isValid() ? (uint8_t)min<uint32_t>(gps.satellites.value(), 254) : INVALID_U8;
  p.gpsFlags = 0;
  if (gpsLastDataMs && now - gpsLastDataMs < 3000) p.gpsFlags |= GPS_DATA;
  if (fix) p.gpsFlags |= GPS_FIX;
  p.fixAgeS = gps.location.isValid() ? (uint16_t)min<uint32_t>(gps.location.age() / 1000, 65534) : INVALID_U16;
  p.tiltDeg = isnan(tiltDeg) ? INVALID_U8 : (uint8_t)constrain((int)lroundf(tiltDeg), 0, 180);
  p.postureFlags = 0;
  if (calibrated) p.postureFlags |= POSTURE_CALIBRATED;
  if (!isnan(tiltDeg) && tiltDeg > TILT_LYING_DEG) p.postureFlags |= POSTURE_LYING;
  if (fallDetected) p.postureFlags |= POSTURE_FALL;
  p.stillS = (uint16_t)min<uint32_t>((now - stillSince) / 1000, 65534);
  p.helmetId = HELMET_ID;
  p.reserved = 0;

  vitalsChar->setValue((uint8_t *)&p, sizeof(p));
  if (bleConnected) vitalsChar->notify();
}

/// 리셋 순간 센서가 SDA를 붙잡고 멈춰 있으면 버스 전체가 막힌다 → SCL을 9번 흔들어 풀어 준다
void i2cBusRecover() {
  pinMode(PIN_SDA, INPUT_PULLUP);
  pinMode(PIN_SCL, OUTPUT_OPEN_DRAIN);
  digitalWrite(PIN_SCL, HIGH);
  delayMicroseconds(10);
  for (int i = 0; i < 9 && digitalRead(PIN_SDA) == LOW; i++) {
    digitalWrite(PIN_SCL, LOW);  delayMicroseconds(10);
    digitalWrite(PIN_SCL, HIGH); delayMicroseconds(10);
  }
  // STOP 신호
  pinMode(PIN_SDA, OUTPUT_OPEN_DRAIN);
  digitalWrite(PIN_SDA, LOW);  delayMicroseconds(10);
  digitalWrite(PIN_SCL, HIGH); delayMicroseconds(10);
  digitalWrite(PIN_SDA, HIGH); delayMicroseconds(10);
}

void setupPPG() {
  ppgOk = ppg.begin(Wire, I2C_SPEED_FAST);
  if (ppgOk) ppg.setup(0x1F, 4, 2, 400, 411, 4096);   // 400sps ÷ 평균 4 = 100sps, 빨강+IR
}

void setupToF() {
  tof.setBus(&Wire);
  tof.setTimeout(100);
  tofOk = tof.init();
  if (tofOk) {
    tof.setDistanceMode(VL53L1X::Short);
    tof.setMeasurementTimingBudget(50000);
    tof.startContinuous(100);
  }
}

/// 빠진 I2C 센서를 다시 찾는다 (10초마다)
void retryI2CSensors() {
  if (ppgOk && tofOk && imuOk) return;
  if (!ppgOk && !tofOk && !imuOk) {   // 셋 다 없으면 버스가 막힌 것
    Wire.end();
    i2cBusRecover();
    Wire.begin(PIN_SDA, PIN_SCL);
    Wire.setClock(400000);
  }
  if (!ppgOk) { setupPPG(); if (ppgOk) Serial.println("MAX30102 다시 찾음"); }
  if (!tofOk) { setupToF(); if (tofOk) Serial.println("VL53L1X 다시 찾음"); }
  if (!imuOk) { imuOk = setupIMU(); if (imuOk) Serial.println("MPU 다시 찾음"); }
  scanI2C();
}

void scanI2C() {
  i2cFound[0] = 0;
  for (uint8_t a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0 && strlen(i2cFound) < sizeof(i2cFound) - 6) {
      char tmp[6];
      snprintf(tmp, sizeof(tmp), "0x%02X ", a);
      strcat(i2cFound, tmp);
    }
  }
}

void printStatus() {
  // 센서 인식 상태 (10초마다 한 번)
  static uint32_t lastSensorLine = 0;
  if (millis() - lastSensorLine >= 10000 || lastSensorLine == 0) {
    lastSensorLine = millis();
    Serial.printf("[센서] MAX30102=%s VL53L1X=%s GY-6500=%s DS18B20=%u개 | I2C 발견: %s(기대: 0x29 0x57 0x68)\n",
                  ppgOk ? "OK" : "없음", tofOk ? "OK" : "없음", imuOk ? "OK" : "없음", dsCount,
                  i2cFound[0] ? i2cFound : "없음 ");
    Serial.printf("[자세] 기준 %s, 기울기 %.0f°, 중력(%.2f, %.2f, %.2f), %s, 무동작 %lus%s\n",
                  calibrated ? "있음" : "없음", tiltDeg, gx, gy, gz, moving ? "움직임" : "정지",
                  (unsigned long)((millis() - stillSince) / 1000), fallDetected ? ", 쓰러짐 감지됨" : "");
    Serial.printf("[ToF] 측정 %lu회, 원시 거리 %umm, 상태 %u(%s)\n", (unsigned long)tofReads, tofLastRaw,
                  tofLastStatus, VL53L1X::rangeStatusToString((VL53L1X::RangeStatus)tofLastStatus));
    Serial.printf("[원시값] GSR=%d(%s) MQ3=%.0f | GPS 글자 %lu, 문장 정상 %lu/오류 %lu, 위성 %d, 위치 %s\n",
                  gsrRaw, gsrContact ? "접촉" : "비접촉", mq3Avg, (unsigned long)gps.charsProcessed(),
                  (unsigned long)gps.passedChecksum(), (unsigned long)gps.failedChecksum(),
                  gps.satellites.isValid() ? (int)gps.satellites.value() : -1,
                  gps.location.isValid() ? "있음" : "없음");
  }
  static const char *names[] = {"정상", "주의", "위험", "비상"};
  Serial.printf("[%s] causes=0x%04X 체온=%.2f(피부 %.2f/바깥 %.2f) 기온=%.1f 습도=%.0f 체감=%.1f "
                "HR=%d%s 호흡=%d%s 스트레스=%d(GSR %d) MQ3=%.0f 거리=%u %s%s BLE=%s\n",
                names[level], causes, coreTemp, skinTemp, outerTemp, ambientTemp, humidity, heatIndex,
                heartRate, hrValid ? "" : "(무효)", respRate, "(PPG)",
                stressScore, gsrScore, mq3Avg, distanceMm, worn ? "착용" : "미착용",
                moving ? " 움직임" : " 정지", bleConnected ? "연결" : "대기");
}

// ============================================================
//  setup / loop
// ============================================================
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n=== 스마트 안전모 시작 ===");

  if (PIN_LED_GREEN >= 0)  pinMode(PIN_LED_GREEN, OUTPUT);
  if (PIN_LED_YELLOW >= 0) pinMode(PIN_LED_YELLOW, OUTPUT);
  pinMode(PIN_LED_RED, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_VIBE, OUTPUT);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  analogReadResolution(12);

  // 시작 표시: LED 차례로
  for (int pin : {PIN_LED_GREEN, PIN_LED_YELLOW, PIN_LED_RED}) {
    if (pin < 0) continue;
    digitalWrite(pin, HIGH); delay(150); digitalWrite(pin, LOW);
  }

  i2cBusRecover();
  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.setClock(400000);
  delay(50);
  scanI2C();

  setupPPG();
  Serial.printf("MAX30102: %s\n", ppgOk ? "OK" : "없음");

  setupToF();
  Serial.printf("VL53L1X: %s\n", tofOk ? "OK" : "없음 (착용으로 간주)");

  imuOk = setupIMU();
  loadCalibration();
  Serial.printf("GY-6500: %s\n", imuOk ? "OK" : "없음");

  setupDS18B20();
  dht.begin();

  GPSSerial.begin(GPS_BAUD, SERIAL_8N1, PIN_GPS_RX, -1);

  setupBLE();
  Serial.printf("BLE 광고 시작: %s\n", deviceName);
}

void loop() {
  static uint32_t tImu = 0, tAdc = 0, tDs = 0, tDht = 0, tEval = 0, tPrint = 0;
  uint32_t now = millis();

  pollPPG(now);
  while (GPSSerial.available()) {
    char ch = GPSSerial.read();
    gps.encode(ch);
    if (gpsEcho) Serial.write(ch);
  }
  if (gps.charsProcessed() != gpsLastChars) { gpsLastChars = gps.charsProcessed(); gpsLastDataMs = now; }
  buttonTask(now);
  tofTask();
  if (now - tImu >= 20)   { tImu = now;  imuTask(now); }
  if (now - tAdc >= 50)   { tAdc = now;  adcTask(now); }
  if (now - tDs >= 1000)  { tDs = now;   dsTask(); }
  if (now - tDht >= 2000) { tDht = now;  dhtTask(); }
  static uint32_t tRetry = 0;
  if (now - tRetry >= 10000) { tRetry = now; retryI2CSensors(); }

  while (Serial.available()) {
    char ch = Serial.read();
    if (ch == 'c' || ch == 'C') calibRequested = true;   // 시리얼로 보정
    if (ch == 'g' || ch == 'G') gpsEcho = !gpsEcho;      // GPS 원문 보기 켜기/끄기
  }
  int cmd = pendingCmd;
  if (cmd >= 0) { pendingCmd = -1; handleCommand((uint8_t)cmd, now); }

  // 1초마다 판단·전송. 버튼·명령으로 상태가 바뀌면 기다리지 않고 바로.
  static bool lastWait = false, lastSos = false, lastNr = false, lastAck = false;
  bool changed = lastWait != waitingResponse || lastSos != sosLatched || lastNr != noResponseLatched || lastAck != managerAck;
  if (changed || now - tEval >= 1000) {
    tEval = now;
    evaluate(now);
    sendVitals(now);
    prevLevel = level;
  }
  lastWait = waitingResponse; lastSos = sosLatched; lastNr = noResponseLatched; lastAck = managerAck;
  if (now - tPrint >= 2000) { tPrint = now; printStatus(); }

  outputTask(now);
}
