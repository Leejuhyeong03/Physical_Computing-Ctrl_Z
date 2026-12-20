// =====================================================================
//  0_common.h - 모든 모듈이 같이 쓰는 것 (아두이노 없이도 컴파일됨)
// =====================================================================
#pragma once
#include <stdint.h>
#include <math.h>

enum Level { NORMAL = 0, CAUTION = 1, DANGER = 2, EMERGENCY = 3 };

inline const char* levelName(Level l) {
  switch (l) {
    case CAUTION:   return "주의";
    case DANGER:    return "위험";
    case EMERGENCY: return "응급";
    default:        return "정상";
  }
}

// 조건이 정해진 시간 이상 '계속' 참인지 확인 (순간적인 튐 무시)
struct Hold {
  uint32_t since = 0;
  bool on = false;
  bool update(bool cond, uint32_t now, uint32_t ms) {
    if (!cond) { on = false; return false; }
    if (!on) { on = true; since = now; }
    return now - since >= ms;
  }
  uint32_t elapsed(uint32_t now) const { return on ? now - since : 0; }
};

// 1차 저역 통과 필터 (지수 이동 평균). fc = 차단 주파수(Hz), fs = 샘플링(Hz)
struct LowPass {
  float a, y = 0; bool init = false;
  LowPass(float fc, float fs) { a = 1.0f - expf(-2.0f * 3.14159265f * fc / fs); }
  float step(float x) { if (!init) { y = x; init = true; } y += a * (x - y); return y; }
  void reset() { init = false; }
};
