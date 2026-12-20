// =====================================================================
//  6_alcohol_MQ3.h
//  6. 알코올 - MQ-3(알코올 센서)
//
//  MQ-3는 안의 히터가 데워져야 제대로 반응함.
//  ① 켜고 3분은 예열 → 판단 안 함 (이때 값이 높게 나오는 게 정상)
//  ② 예열 직후 30초 평균 = '깨끗한 공기' 평소값 (사람마다·환경마다 다르므로 자동 측정)
//  ③ 평소보다 300 이상 오른 상태가 3초 → 주의 (알코올 감지)
//     평소보다 800 이상 오른 상태가 3초 → 위험 (음주 의심, 작업 투입 금지)
//  ④ 4000 이상은 측정 한계 → 분배 저항 확인 안내
//
//  ※ 기준(300·800)은 알코올 솜을 대 보고 실측해서 0_config.h에서 조정.
//    예전에 쓰던 1600 고정값은 예열 상태를 반영하지 못해서 버림.
// =====================================================================
#pragma once
#include "0_common.h"
#include "0_config.h"

struct Alcohol {
  LowPass smooth{0.5f, 10.0f};     // 10Hz로 읽음, 약 2초 평균
  float value = 0;
  uint32_t startMs = 0;
  double baseSum = 0; long baseN = 0; float base = 0;
  Hold c1, c2;
  bool saturated = false;

  bool warming(uint32_t now) const { return now - startMs < ALC_WARMUP_MS; }
  bool baselineDone(uint32_t now) const { return now - startMs >= ALC_WARMUP_MS + ALC_BASELINE_MS; }
  uint32_t warmRemainMs(uint32_t now) const { uint32_t e = now - startMs; return e >= ALC_WARMUP_MS ? 0 : ALC_WARMUP_MS - e; }

  void begin(uint32_t now) { startMs = now; }

  void addSample(int raw, uint32_t now) {
    value = smooth.step((float)raw);
    saturated = value >= ALC_SATURATED;
    if (!warming(now) && !baselineDone(now)) { baseSum += value; baseN++; base = baseSum / baseN; }
  }

  float rise() const { return value - base; }

  Level judge(uint32_t now, const char** why) {
    *why = "";
    if (!baselineDone(now)) { c1.update(false, now, 0); c2.update(false, now, 0); return NORMAL; }
    if (c2.update(rise() >= ALC_RISE_DANGER, now, ALC_HOLD_MS))  { *why = "음주 의심 (작업 투입 금지)"; return DANGER; }
    if (c1.update(rise() >= ALC_RISE_CAUTION, now, ALC_HOLD_MS)) { *why = "알코올 감지"; return CAUTION; }
    if (saturated) *why = "측정 한계 (분배 저항 확인)";
    return NORMAL;
  }
};
