// =====================================================================
//  1_2_heat_DS18B20.h
//  1. 열탈진 · 2. 열사병 - DS18B20(심부체온 센서) ×2
//  (보조: DHT22 체감온도, MAX30102 심박, MPU-9250 무동작)
//
//  [심부체온 추정]
//    [피부]─[A]─[폼 5mm]─[B]─[헬멧 안 공기]
//    심부체온 ≈ A + k × (A − B)
//    붙이고 5분은 안정화 중이라 판단 안 함, 최근 값 이동 평균 사용
//
//  [판단]
//  ┌ 응급  열사병 의심(쓰러짐) : 체온 주의 이상 + 20초 무동작
//  ├ 위험  열사병 의심        : 체온 39.0°C 이상
//  ├ 위험  열탈진 진행        : 체온 주의 + 심박 120 이상 60초
//  ├ 주의  열탈진 주의        : 체온 38.0°C 이상 (체감 32°C 이상이면 37.8°C)
//  │                          또는 심박 120 이상 60초
//  └ 정상
// =====================================================================
#pragma once
#include "0_common.h"
#include "0_config.h"

struct CoreTemp {
  float k = CORE_K_DEFAULT;
  float a = NAN, b = NAN;          // 마지막 A·B
  float core = NAN;                // 추정 심부체온 (평균)
  uint32_t validSince = 0;         // 두 센서가 정상으로 읽히기 시작한 시각
  bool valid = false;
  LowPass smooth{0.05f, 1.0f};     // 1초마다 갱신, 약 20초 평균 효과

  // 센서 값 확인: DS18B20은 실패하면 -127, 85(초기값)
  static bool ok(float t) { return t > -20 && t < 60 && t != 85.0f; }

  void update(float ta, float tb, uint32_t now) {
    a = ta; b = tb;
    if (!ok(ta) || !ok(tb)) { valid = false; core = NAN; smooth.reset(); return; }
    if (!valid) { valid = true; validSince = now; }
    core = smooth.step(ta + k * (ta - tb));
  }

  bool stabilized(uint32_t now) const { return valid && now - validSince >= CORE_STABILIZE_MS; }
  uint32_t remainMs(uint32_t now) const {
    if (!valid) return CORE_STABILIZE_MS;
    uint32_t e = now - validSince;
    return e >= CORE_STABILIZE_MS ? 0 : CORE_STABILIZE_MS - e;
  }
};

// 체감온도 (미국 기상청 Rothfusz 공식). 기온·습도 → 사람이 느끼는 더위
inline float heatIndexC(float tC, float rh) {
  if (isnan(tC) || isnan(rh)) return NAN;
  float T = tC * 9 / 5 + 32;
  float hi = 0.5f * (T + 61 + (T - 68) * 1.2f + rh * 0.094f);
  if (hi >= 80) {
    hi = -42.379f + 2.04901523f * T + 10.14333127f * rh - 0.22475541f * T * rh
         - 0.00683783f * T * T - 0.05481717f * rh * rh + 0.00122874f * T * T * rh
         + 0.00085282f * T * rh * rh - 0.00000199f * T * T * rh * rh;
  }
  return (hi - 32) * 5 / 9;
}


struct HeatResult {
  Level level = NORMAL;
  const char* label = "정상";
  float threshold = T_CAUTION;     // 이번에 적용한 주의 기준 온도
};

struct HeatJudge {
  Hold fastHr;                     // 심박 120 이상 지속 시간

  // core: 추정 심부체온 (안정화 전이면 NAN), hi: 체감온도, hr: 심박(0이면 없음)
  HeatResult update(float core, float hi, int hr, uint32_t stillMs, uint32_t now) {
    HeatResult r;
    r.threshold = (!isnan(hi) && hi >= HEAT_INDEX_HOT) ? T_CAUTION_HOT : T_CAUTION;

    bool hrHigh  = fastHr.update(hr >= HR_HEAT, now, HR_HEAT_HOLD_MS);
    bool tempOk  = !isnan(core);
    bool hot     = tempOk && core >= r.threshold;
    bool veryHot = tempOk && core >= T_DANGER;

    if (hot && stillMs >= STILL_EMERGENCY_MS) { r.level = EMERGENCY; r.label = "열사병 의심 (쓰러짐)"; }
    else if (veryHot)                         { r.level = DANGER;    r.label = "열사병 의심"; }
    else if (hot && hrHigh)                   { r.level = DANGER;    r.label = "열탈진 진행"; }
    else if (hot || hrHigh)                   { r.level = CAUTION;   r.label = "열탈진 주의"; }
    return r;
  }
};
