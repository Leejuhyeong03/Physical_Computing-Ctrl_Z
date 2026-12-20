// =====================================================================
//  5_stress_GroveGSR.h
//  5. 스트레스 - Grove GSR(피부 전도도 센서) + MAX30102 심박
//
//  Grove GSR: 긴장하면 손에 땀이 나서 피부 전기 저항이 낮아짐
//             → 모듈 출력값(analogRead)이 '내려감'
//  여기서는 보기 쉽게 '피부 전도' = 4095 - 값 으로 바꿔서 씀 (클수록 땀 많음)
//
//  ① 평소값: 처음 2분(편안한 상태) 평균 = 피부 전도·심박·RMSSD 기준
//  ② 땀 반응(SCR): 느린 흐름(0.05Hz)보다 3% 이상 갑자기 오르면 1회
//                  (2초 안에 두 번은 안 셈) → 최근 60초 횟수
//  ③ 판단 (몸을 움직이면 땀·심박이 같이 올라서 판단 안 함)
//    1안: (분당 땀 반응 3회 이상 또는 RMSSD가 평소의 절반 이하) 30초 → 주의
//         + 심박이 평소 +20 이상까지 겹쳐 60초 → 위험
//    2안: 지수 = GSR 점수 × 0.6 + 심박 점수 × 0.4
//         40 이상 30초 → 주의, 70 이상 30초 → 위험
//
//  ※ 더위로 흘린 땀도 GSR을 올림. 체온이 높을 때는 열 판단(1·2번)을 먼저 봐야 함.
// =====================================================================
#pragma once
#include "0_common.h"
#include "0_config.h"

struct Stress {
  LowPass smooth{1.0f, GSR_HZ};     // 잡음 제거
  LowPass tonic{0.05f, GSR_HZ};     // 느린 기본 수준
  float sc = 0;                     // 현재 피부 전도 (4095 - 값)
  bool inScr = false;
  uint32_t lastScr = 0;
  uint32_t scr[32]; int scrHead = 0, scrCount = 0;
  int scrPerMin = 0;
  bool contact = false;

  // 평소값
  double scSum = 0; long scN = 0; float scBase = 0;
  long hrSum = 0; int hrN = 0; int hrBase = 0;
  double rmSum = 0; int rmN = 0; float rmBase = 0;
  uint32_t startMs = 0;

  float index = 0;                  // 2안 스트레스 지수
  Hold c1, c2;

  bool baselineDone(uint32_t now) const { return startMs && now - startMs >= STRESS_BASELINE_MS; }

  // GSR 값 하나 넣기 (10Hz)
  void addSample(int raw, uint32_t t) {
    contact = raw > 50 && raw < 4000;                  // 0 근처 = 전극 안 감음, 4095 = 포화
    if (!contact) { smooth.reset(); tonic.reset(); startMs = 0; scSum = scN = 0; return; }
    if (!startMs) startMs = t;
    sc = smooth.step(4095.0f - raw);
    float base = tonic.step(sc);
    if (!baselineDone(t)) { scSum += sc; scN++; scBase = scSum / scN; }

    // 땀 반응: 기본 수준보다 3% 이상 튀면 1회 (내려온 뒤 다시 셈)
    float rise = base > 1 ? (sc - base) / base : 0;
    if (!inScr && rise >= SCR_RISE && t - lastScr > 2000) {
      inScr = true; lastScr = t;
      scr[scrHead] = t; scrHead = (scrHead + 1) % 32; if (scrCount < 32) scrCount++;
    }
    if (inScr && rise < SCR_RISE * 0.5f) inScr = false;

    int n = 0;
    for (int i = 0; i < scrCount; i++) if (t - scr[i] <= 60000) n++;
    scrPerMin = n;
  }

  static float clamp100(float x) { return x < 0 ? 0 : (x > 100 ? 100 : x); }

  // 1초마다 호출. hr: 심박(0=없음), rm: RMSSD(0=없음)
  Level judge(int hr, float rm, uint32_t stillMs, uint32_t now, const char** why) {
    *why = "";
    if (contact && !baselineDone(now)) {               // 평소 심박·RMSSD도 같이 모음
      if (hr > 0) { hrSum += hr; hrN++; hrBase = hrSum / hrN; }
      if (rm > 0) { rmSum += rm; rmN++; rmBase = rmSum / rmN; }
    }
    // 2안 지수 (표시용으로 항상 계산)
    float gsrScore = scBase > 1 ? clamp100(100 * ((sc - scBase) / scBase) / GSR_FULL_RISE) : 0;
    float hrScore  = hr > 0 ? clamp100(100.0f * (hr - STRESS_HR_LOW) / (STRESS_HR_HIGH - STRESS_HR_LOW)) : 0;
    index = STRESS_W_GSR * gsrScore + STRESS_W_HR * hrScore;

    bool usable = contact && baselineDone(now) && stillMs >= STRESS_STILL_MS;
    if (!usable) { c1.update(false, now, 0); c2.update(false, now, 0); return NORMAL; }

    if (STRESS_PLAN == 1) {
      bool sweat = scrPerMin >= SCR_PER_MIN;
      bool hrv   = rm > 0 && rmBase > 0 && rm <= rmBase * RMSSD_DROP;
      bool fast  = hr > 0 && hrBase > 0 && hr >= hrBase + STRESS_HR_DELTA;
      if (c2.update((sweat || hrv) && fast, now, STRESS_HOLD_MS * 2)) { *why = "땀 반응/심박변이 + 빠른 심박"; return DANGER; }
      if (c1.update(sweat || hrv, now, STRESS_HOLD_MS)) { *why = sweat ? "땀 반응 잦음" : "심박변이 감소"; return CAUTION; }
    } else {
      if (c2.update(index >= STRESS_IDX_DANGER, now, STRESS_HOLD_MS))  { *why = "스트레스 지수 높음"; return DANGER; }
      if (c1.update(index >= STRESS_IDX_CAUTION, now, STRESS_HOLD_MS)) { *why = "스트레스 지수 상승"; return CAUTION; }
    }
    return NORMAL;
  }
};
