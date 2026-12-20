// helmet_logic.h
// 밀폐공간 스마트 안전모 - 판단 로직 (하드웨어와 분리)
// 센서 값(Inputs)을 받아 기능별 위험 단계(Outputs)를 계산한다.
// Arduino 함수를 쓰지 않으므로 PC에서도 테스트할 수 있다.
// 모든 기준값은 예시이며, 팀이 측정해 Config에서 조정한다.

#pragma once
#include <stdint.h>
#include <math.h>

enum Level : uint8_t { NORMAL = 0, CAUTION = 1, DANGER = 2, EMERGENCY = 3 };

inline const char* levelName(Level l) {
  switch (l) {
    case NORMAL:    return "NORMAL";
    case CAUTION:   return "CAUTION";
    case DANGER:    return "DANGER";
    default:        return "EMERGENCY";
  }
}

inline Level maxLevel(Level a, Level b) { return a > b ? a : b; }

// 진입 불가 사유 (비트로 묶어서 보냄)
enum BlockReason : uint8_t {
  BLOCK_NOT_WORN   = 1,
  BLOCK_STRAP      = 2,
  BLOCK_ALCOHOL    = 4,
  BLOCK_WARMUP     = 8,   // MQ-3 예열 중
};

enum GpsState : uint8_t { GPS_SEARCHING = 0, GPS_OK = 1, GPS_LOST = 2 };

struct Inputs {
  uint32_t nowMs;

  // 1. 열탈진/열사병
  float tSkin;        // DS18B20 A (피부쪽), °C
  float tTop;         // DS18B20 B (단열층 바깥), °C
  float ambientC;     // DHT22 온도
  float humidity;     // DHT22 습도 %
  float heartBpm;     // MAX30102 심박 (0 = 측정 실패)

  // 2. 실신/의식저하
  float accelG;       // 가속도 크기 (g)
  float gyroDps;      // 회전 속도 크기 (deg/s)

  // 3. 과호흡/급성스트레스
  float breathPerMin; // 호흡수 (0 = 측정 실패)
  float gsrRaw;       // GSR 원시값 0~4095

  // 4. 알코올
  int  alcoholRaw;    // MQ-3 원시값 0~4095
  bool alcoholReady;  // 예열 완료 여부

  // 5. 착용/턱끈
  bool helmetWorn;    // VL53L1X: 머리까지 거리가 가까움
  bool strapFastened; // 근접 센서: 버클 체결

  // 6. 위치
  bool   gpsValid;
  double lat, lng;

  bool sosPressed;
};

struct Config {
  // 1. 열
  float k = 1.0f;                 // 이중 센서 보정 상수 (보정 실험으로 결정)
  float coreCaution = 38.0f;      // 추정 심부체온 주의
  float coreCautionHotEnv = 37.8f;// 더운 환경(체감 32°C 이상)에서는 더 일찍 경고
  float coreDanger = 39.0f;
  float hotHeatIndex = 32.0f;     // 체감온도 기준 (°C)
  float hrHigh = 120.0f;          // 지속되는 고심박
  uint32_t hrHighHoldMs = 60000;  // 60초 이상 지속
  uint32_t exhaustStillMs = 20000;// 고체온 + 20초 무동작 = 탈진 의심

  // 2. 실신
  float impactG = 2.5f;           // 충격 기준
  float stillAccelTol = 0.15f;    // |a-1g| 이내면 정지
  float stillGyro = 10.0f;        // 회전 10deg/s 이하면 정지
  uint32_t afterImpactStillMs = 10000; // 충격 후 10초 무동작 = 비상
  uint32_t impactWindowMs = 15000;
  uint32_t longStillMs = 90000;   // 충격 없이 90초 무동작 = 주의(확인 호출)
  float hrLow = 45.0f;            // 비정상 심박
  float hrVeryHigh = 150.0f;
  uint32_t hrAbnormalHoldMs = 10000;

  // 3. 과호흡/스트레스
  float breathHigh = 25.0f;       // 분당 호흡수
  float stressHr = 110.0f;
  float gsrRatio = 1.3f;          // 기준 대비 30% 상승
  uint32_t stressDangerMs = 120000; // 2분 지속 = 위험

  // 4. 알코올
  int alcoholThreshold = 2000;    // 원시값 (팀이 측정해서 정함)

  // 5. 착용/턱끈
  uint32_t wearGraceMs = 3000;    // 고쳐 쓰는 시간 3초 유예

  // 6. 위치
  uint32_t gpsLostMs = 10000;     // 10초 수신 없으면 신호 상실
};

struct Site { const char* name; double lat; double lng; };

struct Outputs {
  Level heat = NORMAL, faint = NORMAL, stress = NORMAL, alcohol = NORMAL, wear = NORMAL;
  Level overall = NORMAL;
  float tCore = 0, heatIndex = 0, gsrBaseline = 0;
  bool impactRecent = false, still = false;
  bool entryOk = false;
  uint8_t blockReasons = 0;
  GpsState gps = GPS_SEARCHING;
  const char* site = "UNKNOWN";
  double lastLat = 0, lastLng = 0;
  bool sos = false;
};

// 두 좌표 사이 거리 (m)
inline double distanceM(double lat1, double lng1, double lat2, double lng2) {
  const double R = 6371000.0, d2r = 0.017453292519943295;
  double dLat = (lat2 - lat1) * d2r, dLng = (lng2 - lng1) * d2r;
  double a = sin(dLat / 2) * sin(dLat / 2) +
             cos(lat1 * d2r) * cos(lat2 * d2r) * sin(dLng / 2) * sin(dLng / 2);
  return 2 * R * atan2(sqrt(a), sqrt(1 - a));
}

// 체감온도 (미국 기상청 Rothfusz 식, °C 입출력)
inline float heatIndexC(float tC, float rh) {
  float t = tC * 9.0f / 5.0f + 32.0f;
  float hi = 0.5f * (t + 61.0f + (t - 68.0f) * 1.2f + rh * 0.094f);
  if (hi >= 80.0f) {
    hi = -42.379f + 2.04901523f * t + 10.14333127f * rh - 0.22475541f * t * rh
         - 0.00683783f * t * t - 0.05481717f * rh * rh + 0.00122874f * t * t * rh
         + 0.00085282f * t * rh * rh - 0.00000199f * t * t * rh * rh;
  }
  return (hi - 32.0f) * 5.0f / 9.0f;
}

class HelmetLogic {
 public:
  Config cfg;
  const Site* sites = nullptr;
  int siteCount = 0;
  float siteRadiusM = 15.0f;

  Outputs update(const Inputs& in) {
    Outputs o;
    uint32_t now = in.nowMs;
    bool hrValid = in.heartBpm > 0;

    // ---------- 2. 움직임 상태 (1번에서도 씀) ----------
    if (in.accelG > cfg.impactG) lastImpact = now, hadImpact = true;
    o.impactRecent = hadImpact && (now - lastImpact) < cfg.impactWindowMs;

    bool stillNow = fabsf(in.accelG - 1.0f) < cfg.stillAccelTol && in.gyroDps < cfg.stillGyro;
    if (stillNow) { if (!still) { still = true; stillSince = now; } }
    else still = false;
    uint32_t stillFor = still ? now - stillSince : 0;
    o.still = still;

    bool hrAbnormal = hrValid && (in.heartBpm < cfg.hrLow || in.heartBpm > cfg.hrVeryHigh);
    uint32_t hrAbnFor = hold(hrAbnormal, hrAbnOn, hrAbnSince, now);

    // ---------- 1. 열탈진/열사병 ----------
    o.tCore = in.tSkin + cfg.k * (in.tSkin - in.tTop);
    o.heatIndex = heatIndexC(in.ambientC, in.humidity);
    float caution = o.heatIndex >= cfg.hotHeatIndex ? cfg.coreCautionHotEnv : cfg.coreCaution;
    uint32_t hrHighFor = hold(hrValid && in.heartBpm >= cfg.hrHigh, hrHighOn, hrHighSince, now);
    bool hrHighLong = hrHighFor >= cfg.hrHighHoldMs;

    if (o.tCore >= caution || hrHighLong) o.heat = CAUTION;
    if (o.tCore >= cfg.coreDanger || (o.tCore >= caution && hrHighLong)) o.heat = DANGER;
    if (o.tCore >= caution && stillFor >= cfg.exhaustStillMs) o.heat = EMERGENCY; // 고체온 + 쓰러져 움직임 없음

    // ---------- 2. 실신/의식저하 ----------
    if (stillFor >= cfg.longStillMs) o.faint = CAUTION;
    if (hrAbnFor >= cfg.hrAbnormalHoldMs) o.faint = DANGER;
    if (o.impactRecent && stillFor >= cfg.afterImpactStillMs) o.faint = EMERGENCY;
    if (stillFor >= cfg.afterImpactStillMs && hrAbnormal) o.faint = EMERGENCY;

    // ---------- 3. 과호흡/급성스트레스 ----------
    if (!gsrInit) { gsrBase = in.gsrRaw; gsrInit = true; }
    bool gsrHigh = gsrBase > 1 && in.gsrRaw >= gsrBase * cfg.gsrRatio;
    bool breathHigh = in.breathPerMin >= cfg.breathHigh;
    bool stressed = breathHigh && ((hrValid && in.heartBpm >= cfg.stressHr) || gsrHigh);
    if (!stressed && !gsrHigh) gsrBase += (in.gsrRaw - gsrBase) * 0.01f; // 평상시에만 기준 갱신
    o.gsrBaseline = gsrBase;
    uint32_t stressFor = hold(stressed, stressOn, stressSince, now);
    if (stressed) o.stress = stressFor >= cfg.stressDangerMs ? DANGER : CAUTION;

    // ---------- 4. 알코올 ----------
    bool drunk = in.alcoholReady && in.alcoholRaw >= cfg.alcoholThreshold;
    if (drunk) o.alcohol = DANGER;

    // ---------- 5. 착용/턱끈 ----------
    uint32_t notWornFor = hold(!in.helmetWorn, notWornOn, notWornSince, now);
    uint32_t strapOpenFor = hold(in.helmetWorn && !in.strapFastened, strapOn, strapSince, now);
    if (strapOpenFor >= cfg.wearGraceMs) o.wear = CAUTION;
    if (notWornFor >= cfg.wearGraceMs) o.wear = DANGER;

    // 진입 허가: 유예 없이 현재 상태로 판단
    if (!in.helmetWorn) o.blockReasons |= BLOCK_NOT_WORN;
    if (!in.strapFastened) o.blockReasons |= BLOCK_STRAP;
    if (!in.alcoholReady) o.blockReasons |= BLOCK_WARMUP;
    if (drunk) o.blockReasons |= BLOCK_ALCOHOL;
    o.entryOk = o.blockReasons == 0;

    // ---------- 6. 위치 ----------
    if (in.gpsValid) {
      lastLat = in.lat; lastLng = in.lng; lastFix = now; hasFix = true;
      o.gps = GPS_OK;
    } else if (hasFix && now - lastFix > cfg.gpsLostMs) {
      o.gps = GPS_LOST;
    } else {
      o.gps = hasFix ? GPS_OK : GPS_SEARCHING;   // 잠깐 끊긴 건 OK 유지
    }
    o.lastLat = lastLat; o.lastLng = lastLng;
    if (hasFix) {
      for (int i = 0; i < siteCount; i++)
        if (distanceM(lastLat, lastLng, sites[i].lat, sites[i].lng) <= siteRadiusM) {
          o.site = sites[i].name; break;
        }
    }

    // ---------- 종합 ----------
    o.sos = in.sosPressed;
    o.overall = maxLevel(maxLevel(o.heat, o.faint), maxLevel(maxLevel(o.stress, o.alcohol), o.wear));
    if (o.sos) o.overall = EMERGENCY;
    return o;
  }

 private:
  // 조건이 계속 참인 시간을 잰다 (ms)
  static uint32_t hold(bool cond, bool& on, uint32_t& since, uint32_t now) {
    if (cond) { if (!on) { on = true; since = now; } return now - since; }
    on = false; return 0;
  }

  bool still = false, hadImpact = false;
  uint32_t stillSince = 0, lastImpact = 0;
  bool hrAbnOn = false, hrHighOn = false, stressOn = false, notWornOn = false, strapOn = false;
  uint32_t hrAbnSince = 0, hrHighSince = 0, stressSince = 0, notWornSince = 0, strapSince = 0;
  bool gsrInit = false; float gsrBase = 0;
  bool hasFix = false; uint32_t lastFix = 0; double lastLat = 0, lastLng = 0;
};
