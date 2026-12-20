// =====================================================================
//  밀폐공간 스마트 안전모 - 열탈진·열사병 감지 모듈 (ESP32-C3 Super Mini)
//  보드 설정: ESP32C3 Dev Module, USB CDC On Boot = Enabled (시리얼 모니터용)
//
//  센서
//    DS18B20 x2  : 이중 센서 체온 (A = 피부쪽, B = 단열층 바깥쪽)  GPIO2
//    DHT22       : 주변 온습도 -> 체감온도                          GPIO4
//    MAX30102    : 심박 (I2C 0x57)                                   SDA 6 / SCL 5
//    MPU-9250     : 움직임 (I2C 0x68, 탈진 판단용)                    SDA 6 / SCL 5
//  출력         : 빨강 LED 7 하나 (부저·진동모터는 뺌, 관리자 알림은 시리얼/통신으로)
//
//  판단 (기준값은 예시, 팀 측정으로 조정)
//    주의 : 추정 체온 38.0°C 이상 (체감 32°C 이상이면 37.8°C)
//           또는 심박 120 이상이 60초 지속
//    위험 : 추정 체온 39.0°C 이상, 또는 주의 체온 + 고심박 60초
//    비상 : 주의 체온 + 20초 무동작 (탈진 의심)
//
//  시리얼 명령 : "k=1.2" 입력 -> 보정 상수 k 변경
// =====================================================================

#define SIMULATION 0   // 1 = Wokwi (심박을 가변저항으로 대체), 0 = 실물

#include <Wire.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <DHT.h>
#if !SIMULATION
#include <MAX30105.h>    // SparkFun MAX3010x 라이브러리 (MAX30102 지원)
#include <heartRate.h>
#endif

// ---------------- 핀 (통합 설계도, ESP32-C3 Super Mini) ----------------
#define PIN_ONEWIRE  2
#define PIN_DHT      4
#define PIN_SDA      6
#define PIN_SCL      5
#define PIN_LED_R    7   // 빨강 LED 하나 (헬멧 뒤쪽 바깥)
#if SIMULATION
#define PIN_SIM_HR   3     // 가변저항 -> 심박 40~180 (Wokwi 전용)
#endif

// ---------------- 기준값 ----------------
float K = 1.0;                              // 이중 센서 보정 상수 (보정 실험으로 결정)
const float CORE_CAUTION     = 38.0;
const float CORE_CAUTION_HOT = 37.8;        // 체감온도가 높으면 더 일찍 경고
const float CORE_DANGER      = 39.0;
const float HOT_HEAT_INDEX   = 32.0;        // 체감온도 기준 (°C)
const float HR_HIGH          = 120;
const uint32_t HR_HIGH_HOLD_MS   = 60000;   // 고심박 60초 지속
const uint32_t EXHAUST_STILL_MS  = 20000;   // 고체온 + 20초 무동작 = 탈진 의심
const uint32_t STABILIZE_MS = SIMULATION ? 10000 : 300000;  // 단열 폼이 데워질 때까지 (실물 5분)

// ---------------- 판단 부분 (센서와 분리) ----------------
enum Level { NORMAL, CAUTION, DANGER, EMERGENCY };
const char* LEVEL_KO[] = { "정상", "주의", "위험", "비상" };

struct HeatInputs {
  uint32_t now;
  float tSkin, tTop;       // DS18B20 A, B (°C)
  float ambientC, humidity;// DHT22
  float heartBpm;          // 0 = 측정 안 됨
  bool  still;             // 무동작 여부
};

struct HeatState {          // 시간을 재는 값들
  bool hrHighOn = false;  uint32_t hrHighSince = 0;
  bool stillOn  = false;  uint32_t stillSince  = 0;
};

struct HeatResult {
  Level level;
  float tCore, heatIndex;
  uint32_t hrHighFor, stillFor;
  bool stabilizing;
  const char* reason;
};

// 체감온도 (미국 기상청 Rothfusz 식, °C 입출력)
float heatIndexC(float tC, float rh) {
  float t = tC * 9.0 / 5.0 + 32.0;
  float hi = 0.5 * (t + 61.0 + (t - 68.0) * 1.2 + rh * 0.094);
  if (hi >= 80.0) {
    hi = -42.379 + 2.04901523 * t + 10.14333127 * rh - 0.22475541 * t * rh
         - 0.00683783 * t * t - 0.05481717 * rh * rh + 0.00122874 * t * t * rh
         + 0.00085282 * t * rh * rh - 0.00000199 * t * t * rh * rh;
  }
  return (hi - 32.0) * 5.0 / 9.0;
}

// 조건이 계속 참인 시간(ms)
uint32_t holdTime(bool cond, bool& on, uint32_t& since, uint32_t now) {
  if (cond) { if (!on) { on = true; since = now; } return now - since; }
  on = false; return 0;
}

HeatResult evaluateHeat(const HeatInputs& in, HeatState& st) {
  HeatResult r;
  r.tCore = in.tSkin + K * (in.tSkin - in.tTop);           // 이중 센서 심부체온 추정
  r.heatIndex = heatIndexC(in.ambientC, in.humidity);
  r.hrHighFor = holdTime(in.heartBpm >= HR_HIGH, st.hrHighOn, st.hrHighSince, in.now);
  r.stillFor  = holdTime(in.still, st.stillOn, st.stillSince, in.now);
  r.stabilizing = in.now < STABILIZE_MS;

  float caution = r.heatIndex >= HOT_HEAT_INDEX ? CORE_CAUTION_HOT : CORE_CAUTION;
  bool hotBody  = !r.stabilizing && r.tCore >= caution;     // 안정화 전에는 체온 판단 안 함
  bool hrLong   = r.hrHighFor >= HR_HIGH_HOLD_MS;

  r.level = NORMAL;  r.reason = "-";
  if (hrLong)  { r.level = CAUTION; r.reason = "심박 120 이상 60초 지속"; }
  if (hotBody) { r.level = CAUTION; r.reason = "추정 체온 주의 기준 이상"; }
  if (!r.stabilizing && r.tCore >= CORE_DANGER) { r.level = DANGER; r.reason = "추정 체온 39.0°C 이상"; }
  else if (hotBody && hrLong)                   { r.level = DANGER; r.reason = "고체온 + 고심박 60초"; }
  if (hotBody && r.stillFor >= EXHAUST_STILL_MS) { r.level = EMERGENCY; r.reason = "고체온 + 20초 무동작 (탈진 의심)"; }
  return r;
}

// ---------------- 센서 ----------------
OneWire oneWire(PIN_ONEWIRE);
DallasTemperature temps(&oneWire);
DHT dht(PIN_DHT, DHT22);
#if !SIMULATION
MAX30105 hrSensor;
#endif

HeatInputs in;
HeatState state;
HeatResult res;

// MPU-9250 / MPU-6500 / MPU6050: 레지스터 직접 읽기 (가속도·자이로 부분 공통)
const uint8_t MPU_ADDR = 0x68;
float accelLsb = 16384, gyroLsb = 131;
bool mpuOk = false;

uint8_t mpuReadReg(uint8_t reg) {
  Wire.beginTransmission(MPU_ADDR); Wire.write(reg); Wire.endTransmission(false);
  Wire.requestFrom((int)MPU_ADDR, 1);
  return Wire.read();
}

void mpuInit() {
  Wire.beginTransmission(MPU_ADDR); Wire.write(0x6B); Wire.write(0x00);
  mpuOk = Wire.endTransmission() == 0;                                     // 응답 없으면 미연결
  Wire.beginTransmission(MPU_ADDR); Wire.write(0x1C); Wire.write(0x10); Wire.endTransmission(); // ±8g
  Wire.beginTransmission(MPU_ADDR); Wire.write(0x1B); Wire.write(0x08); Wire.endTransmission(); // ±500°/s
  const float aTab[] = {16384, 8192, 4096, 2048}, gTab[] = {131, 65.5, 32.8, 16.4};
  accelLsb = aTab[(mpuReadReg(0x1C) >> 3) & 3];
  gyroLsb  = gTab[(mpuReadReg(0x1B) >> 3) & 3];
}

bool mpuIsStill() {
  if (!mpuOk) return false;                         // 센서가 없으면 무동작으로 보지 않음
  Wire.beginTransmission(MPU_ADDR); Wire.write(0x3B); Wire.endTransmission(false);
  if (Wire.requestFrom((int)MPU_ADDR, 14) != 14) return false;
  int16_t v[7];
  for (int i = 0; i < 7; i++) v[i] = (Wire.read() << 8) | Wire.read();
  float ax = v[0] / accelLsb, ay = v[1] / accelLsb, az = v[2] / accelLsb;
  float gx = v[4] / gyroLsb,  gy = v[5] / gyroLsb,  gz = v[6] / gyroLsb;
  float a = sqrt(ax * ax + ay * ay + az * az);
  float g = sqrt(gx * gx + gy * gy + gz * gz);
  return fabs(a - 1.0) < 0.15 && g < 10;            // 1g 근처 + 회전 거의 없음 = 정지
}

// MAX30102 심박: 박동 간격 4개 평균
#if !SIMULATION
float bpmAvg = 0, bpmBuf[4] = {0}; int bpmIdx = 0; uint32_t lastBeat = 0;
void readHeart() {
  long ir = hrSensor.getIR();
  if (ir < 30000) { bpmAvg = 0; return; }           // 피부 접촉 없음 (이마는 손가락보다 신호가 약해 기준을 낮춤)
  if (checkForBeat(ir)) {
    uint32_t d = millis() - lastBeat; lastBeat = millis();
    float bpm = 60000.0 / d;
    if (bpm > 30 && bpm < 220) {
      bpmBuf[bpmIdx++ % 4] = bpm;
      int n = bpmIdx < 4 ? bpmIdx : 4;
      float sum = 0; for (int i = 0; i < n; i++) sum += bpmBuf[i];
      bpmAvg = sum / n;
    }
  }
}
#endif

// ---------------- 1차 알림 (빨강 LED 하나) ----------------
// 정상·주의: 꺼짐 / 위험: 켜짐 / 응급: 빠르게 깜빡임
void alertOutput(Level lvl, uint32_t now) {
  bool r = false;
  if (lvl == DANGER)    r = true;
  if (lvl == EMERGENCY) r = (now % 300) < 150;
  digitalWrite(PIN_LED_R, r);
}

// ---------------- 출력 ----------------
void printStatus() {
  Serial.printf("[%s] 추정체온 %.2f°C (A %.2f / B %.2f, k=%.2f) | 체감 %.1f°C | 심박 %.0f",
                LEVEL_KO[res.level], res.tCore, in.tSkin, in.tTop, K, res.heatIndex, in.heartBpm);
  if (res.hrHighFor) Serial.printf(" (120↑ %lu초째)", (unsigned long)(res.hrHighFor / 1000));
  Serial.printf(" | 움직임 %s", in.still ? "없음" : "있음");
  if (res.stillFor) Serial.printf(" (%lu초째)", (unsigned long)(res.stillFor / 1000));
  if (res.stabilizing) Serial.printf(" | 체온 센서 안정화 중 %lu초 남음", (unsigned long)((STABILIZE_MS - in.now) / 1000));
  Serial.println();
}

void readSerialCommand() {          // "k=1.25" 입력 처리
  static char buf[16]; static int n = 0;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') {
      buf[n] = 0;
      if (n > 2 && buf[0] == 'k' && buf[1] == '=') { K = atof(buf + 2); Serial.printf(">> k = %.2f\n", K); }
      n = 0;
    } else if (n < 15) buf[n++] = c;
  }
}

void setup() {
  Serial.begin(115200);
  Wire.begin(PIN_SDA, PIN_SCL);
  pinMode(PIN_LED_R, OUTPUT);

  temps.begin();
  temps.setWaitForConversion(false);      // 변환(최대 0.75초)을 기다리지 않아 다른 센서가 멈추지 않음
  temps.requestTemperatures();
  Serial.printf("DS18B20 %d개 발견 (2개여야 함)\n", temps.getDeviceCount());

  dht.begin();
  mpuInit();
  if (!mpuOk) Serial.println("MPU-9250 응답 없음: 무동작 판단 꺼짐");

#if SIMULATION
  analogReadResolution(12);
#else
  if (!hrSensor.begin(Wire, I2C_SPEED_FAST)) Serial.println("MAX30102 응답 없음");
  hrSensor.setup();                       // 기본 설정 (LED 밝기 0x1F)
  hrSensor.setPulseAmplitudeRed(0x0A);
  hrSensor.setPulseAmplitudeGreen(0);
#endif

  in.tSkin = in.tTop = 36.5;
  in.ambientC = 25; in.humidity = 50;
  Serial.println("열탈진·열사병 감지 모듈 시작");
}

void loop() {
  uint32_t now = millis();
  static uint32_t tImu = 0, tTemp = 0, tDht = 0, tPrint = 0;
  static Level lastLevel = NORMAL;

#if SIMULATION
  in.heartBpm = 40 + analogRead(PIN_SIM_HR) * 140.0 / 4095;
#else
  readHeart();                            // 박동을 놓치지 않게 매 루프마다
  in.heartBpm = bpmAvg;
#endif

  if (now - tImu >= 50) { tImu = now; in.still = mpuIsStill(); }

  if (now - tTemp >= 1000) {              // 지난번 요청 결과를 읽고 새로 요청
    tTemp = now;
    float a = temps.getTempCByIndex(0), b = temps.getTempCByIndex(1);
    if (a == DEVICE_DISCONNECTED_C || b == DEVICE_DISCONNECTED_C) Serial.println("DS18B20 읽기 실패: 배선과 4.7kΩ 풀업 확인");
    else { in.tSkin = a; in.tTop = b; }
    temps.requestTemperatures();
  }

  if (now - tDht >= 2000) {
    tDht = now;
    float t = dht.readTemperature(), h = dht.readHumidity();
    if (isnan(t) || isnan(h)) Serial.println("DHT22 읽기 실패");
    else { in.ambientC = t; in.humidity = h; }
  }

  readSerialCommand();
  in.now = now;
  res = evaluateHeat(in, state);
  alertOutput(res.level, now);

  if (res.level != lastLevel) {
    Serial.printf(">> %s -> %s : %s\n", LEVEL_KO[lastLevel], LEVEL_KO[res.level], res.reason);
    lastLevel = res.level;
  }
  if (now - tPrint >= 2000) { tPrint = now; printStatus(); }
}
