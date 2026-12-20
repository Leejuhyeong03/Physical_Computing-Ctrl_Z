// =====================================================================
//  3_heart_rate_MAX30102.h
//  3. 심박 - MAX30102(심박 센서)
//
//  ① 접촉: IR 값이 CONTACT_IR 이상이면 이마에 닿은 것
//  ② 박동: 심장이 뛸 때마다 피가 몰려 IR이 살짝 '내려갔다 올라감'
//          → 큰 흐름(DC)을 빼고 남은 떨림(AC)을 뒤집어 봉우리를 찾음
//  ③ BPM: 봉우리 간격 → 60000 / 간격(ms). 40~200 밖이면 버림, 최근 4박 평균
//  ④ 판단: 2안 110 주의 / 140 위험, 1안 평소값 +20 (30초 지속)
//          45 미만이 15초 지속되면 위험 (의식저하 신호)
// =====================================================================
#pragma once
#include "0_common.h"
#include "0_config.h"

struct HeartRate {
  // --- 신호 처리 ---
  LowPass dc{0.5f, FS_HZ};       // 느린 흐름 (호흡·자세 변화 포함) 제거용
  LowPass smooth{5.0f, FS_HZ};   // 잡음 제거
  float prev = 0, prev2 = 0;     // 직전 두 값 (봉우리 찾기)
  float peakAmp = 0;             // 최근 봉우리 크기 (자동 기준)
  uint32_t lastBeat = 0;
  int beats[4] = {0, 0, 0, 0}; int nBeats = 0, idx = 0;
  bool contact = false;
  int bpm = 0;                   // 0 = 아직 없음
  uint16_t ibi[16]; int nIbi = 0, ibiIdx = 0;   // 박동 간격(ms) 기록 → 스트레스(RMSSD)에 씀

  // RMSSD: 연속한 박동 간격 차이의 제곱 평균의 제곱근. 긴장하면 작아짐 (0 = 계산 불가)
  float rmssd() const {
    if (nIbi < 5) return 0;
    double s = 0; int n = 0;
    for (int i = 1; i < nIbi; i++) {
      int a = ibi[(ibiIdx - i + 16) % 16], b = ibi[(ibiIdx - i - 1 + 16) % 16];
      s += (double)(a - b) * (a - b); n++;
    }
    return n ? sqrtf(s / n) : 0;
  }

  // --- 판단 ---
  Hold high, veryHigh, low;
  long baseSum = 0; int baseN = 0; int baseline = 0;   // 1안 평소값

  void reset() { dc.reset(); smooth.reset(); nBeats = idx = 0; nIbi = ibiIdx = 0; bpm = 0; peakAmp = 0; lastBeat = 0; }

  // 샘플 하나 넣기 (100Hz). 새 박동이 잡히면 true
  bool addSample(long ir, uint32_t t) {
    contact = ir >= CONTACT_IR;
    if (!contact) { reset(); return false; }
    float ac = -(ir - dc.step((float)ir));      // 뒤집어서 박동을 봉우리로
    float s = smooth.step(ac);
    bool beat = false;
    // 직전 값이 양옆보다 크고, 최근 봉우리 크기의 절반 이상이면 박동
    if (prev > prev2 && prev >= s && prev > 0.5f * peakAmp && t - lastBeat > 300) {
      if (lastBeat) {
        int b = (int)(60000UL / (t - lastBeat));
        if (b >= HR_MIN_BPM && b <= HR_MAX_BPM) {
          ibi[ibiIdx] = (uint16_t)(t - lastBeat); ibiIdx = (ibiIdx + 1) % 16; if (nIbi < 16) nIbi++;
          beats[idx] = b; idx = (idx + 1) % 4; if (nBeats < 4) nBeats++;
          int sum = 0; for (int i = 0; i < nBeats; i++) sum += beats[i];
          bpm = sum / nBeats; beat = true;
        }
      }
      lastBeat = t;
      peakAmp = peakAmp * 0.7f + prev * 0.3f;
    }
    peakAmp *= 0.9995f;                          // 기준이 너무 커지지 않게 천천히 줄임
    if (t - lastBeat > 3000) bpm = 0;            // 3초 동안 박동 없으면 측정 끊김
    prev2 = prev; prev = s;
    return beat;
  }

  // 1초마다 호출: 심박 이상 판단
  Level judge(uint32_t now, const char** why) {
    *why = "";
    if (!contact || bpm == 0) { high.update(false, now, 0); veryHigh.update(false, now, 0); low.update(false, now, 0); return NORMAL; }

    if (HR_PLAN == 1 && now < HR_BASELINE_MS) { baseSum += bpm; baseN++; baseline = baseSum / baseN; }

    int caution = HR_PLAN == 1 ? baseline + HR_P1_DELTA : HR_P2_CAUTION;
    int danger  = HR_PLAN == 1 ? baseline + HR_P1_DELTA : HR_P2_DANGER;
    uint32_t dangerHold = HR_PLAN == 1 ? HR_HOLD_MS * 2 : HR_HOLD_MS;   // 1안: 60초 지속이면 위험

    bool isLow  = low.update(bpm < HR_LOW_BPM, now, HR_LOW_HOLD_MS);
    bool isVery = veryHigh.update(bpm >= danger, now, dangerHold);
    bool isHigh = high.update(bpm >= caution, now, HR_HOLD_MS);

    if (isLow)  { *why = "심박 너무 느림 (의식저하 의심)"; return DANGER; }
    if (isVery) { *why = "빈맥 지속"; return DANGER; }
    if (isHigh) { *why = "심박 높음"; return CAUTION; }
    return NORMAL;
  }
};
