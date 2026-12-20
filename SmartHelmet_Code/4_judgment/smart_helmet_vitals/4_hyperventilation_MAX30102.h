// =====================================================================
//  4_hyperventilation_MAX30102.h
//  4. 과호흡 - MAX30102(심박 센서) 신호로 호흡수 추정
//
//  숨을 들이쉬고 내쉴 때마다 IR 신호 전체가 천천히(분당 6~40회) 출렁임.
//  ① 2단 저역 필터(0.6Hz)로 심박 떨림(1~3Hz)을 걸러내고
//  ② 아주 느린 흐름(0.05Hz, 자세·땀 변화)을 빼서 호흡 출렁임만 남김
//  ③ 봉우리를 세되, 골짜기를 한 번 지나야 다음 봉우리로 인정
//     (1.5초 안에 두 번은 안 셈 → 최대 분당 40회)
//  ④ 최근 60초 동안 센 횟수 = 분당 호흡수
//  ⑤ 몸을 움직이는 중이면 판단 안 함 (운동 때문에 숨찬 것과 구분)
//
//  ※ 전용 호흡 센서보다 정확도가 낮은 '추정값'. 경향 파악용.
// =====================================================================
#pragma once
#include "0_common.h"
#include "0_config.h"

struct Respiration {
  LowPass lp1{0.6f, FS_HZ}, lp2{0.6f, FS_HZ};   // 2단 → 심박 성분 더 많이 제거
  LowPass base{0.05f, FS_HZ};                    // 아주 느린 변화 제거
  float prev = 0, prev2 = 0, amp = 0;
  bool armed = true;                              // 골짜기를 지나야 다음 봉우리를 셈
  uint32_t lastPeak = 0, startMs = 0;
  uint32_t peaks[48]; int head = 0, count = 0;    // 최근 봉우리 시각
  int rpm = 0;                                    // 분당 호흡수 (0 = 아직)
  bool ready = false;
  Hold over1, over2;

  void reset() { lp1.reset(); lp2.reset(); base.reset(); count = head = 0; rpm = 0; amp = 0; ready = false; startMs = 0; armed = true; }

  void addSample(long ir, bool contact, uint32_t t) {
    if (!contact) { reset(); return; }
    if (!startMs) startMs = t;
    float x = lp2.step(lp1.step((float)ir));
    float r = x - base.step(x);
    if (!armed && r < -0.3f * amp) armed = true;   // 숨을 내쉰 골짜기 확인
    if (armed && prev > prev2 && prev >= r && prev > 0.4f * amp && t - lastPeak > 1500) {
      armed = false;
      peaks[head] = t; head = (head + 1) % 48; if (count < 48) count++;
      lastPeak = t;
      amp = amp * 0.7f + prev * 0.3f;
    }
    amp *= 0.9998f;
    prev2 = prev; prev = r;

    // 최근 60초 안의 봉우리 수
    int n = 0;
    for (int i = 0; i < count; i++) if (t - peaks[i] <= RR_WINDOW_MS) n++;
    uint32_t span = t - startMs;
    ready = span >= 30000;                               // 최소 30초는 모아야 계산
    rpm = ready ? (int)(n * 60000.0f / (span < RR_WINDOW_MS ? span : RR_WINDOW_MS) + 0.5f) : 0;
  }

  // 1초마다 호출
  Level judge(uint32_t stillMs, uint32_t now, const char** why) {
    *why = "";
    bool usable = ready && stillMs >= RR_STILL_MS;
    if (!usable) { over1.update(false, now, 0); over2.update(false, now, 0); return NORMAL; }

    if (RR_PLAN == 1) {
      if (over2.update(rpm > RR_P1_LIMIT, now, RR_HOLD_MS * 2)) { *why = "호흡 빠름 60초 지속"; return DANGER; }
      if (over1.update(rpm > RR_P1_LIMIT, now, RR_HOLD_MS))     { *why = "호흡 빠름"; return CAUTION; }
    } else {
      if (over2.update(rpm >= RR_P2_DANGER, now, RR_HOLD_MS))   { *why = "과호흡 의심"; return DANGER; }
      if (over1.update(rpm >= RR_P2_CAUTION, now, RR_HOLD_MS))  { *why = "호흡 빠름"; return CAUTION; }
    }
    return NORMAL;
  }
};
