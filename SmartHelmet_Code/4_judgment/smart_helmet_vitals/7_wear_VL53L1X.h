// =====================================================================
//  7_wear_VL53L1X.h
//  7. 착용 여부 - VL53L1X(레이저 거리 센서 모듈)
//
//  헬멧 안쪽 정수리 부근에서 아래(머리)를 향해 거리를 잼.
//  ① 20~100mm  → 머리가 있음 = 착용
//     20mm 미만 → 보호필름·이물이 창을 가린 것으로 보고 무시 (보조 판단 사용)
//  ② 거리 측정이 안 될 때는 MAX30102 이마 접촉(IR)으로 보조 판단
//  ③ 벗은 상태가 5초 → 주의, 30초 → 위험 (작업 중 안전모 미착용)
//
//  ※ 센서 창의 보호필름을 떼지 않으면 항상 15mm 정도로 나옴.
// =====================================================================
#pragma once
#include "0_common.h"
#include "0_config.h"

struct Wear {
  int mm = -1;                     // 최근 거리 (-1 = 측정 없음)
  bool blocked = false;            // 창 가림 의심
  bool worn = false;
  Hold off1, off2;

  // mm: 거리(-1 = 없음), skinContact: MAX30102 접촉 여부
  void update(int distMm, bool skinContact) {
    mm = distMm;
    blocked = distMm >= 0 && distMm < WEAR_MIN_MM;
    bool tofOk = distMm >= WEAR_MIN_MM;
    if (tofOk) worn = distMm <= WEAR_MM;
    else       worn = skinContact;               // 거리 못 재면 이마 접촉으로 대신
  }

  Level judge(uint32_t now, const char** why) {
    *why = blocked ? "센서 창 가림 의심 (보호필름 확인)" : "";
    if (off2.update(!worn, now, WEAR_OFF_DANGER_MS)) { *why = "안전모 미착용 30초"; return DANGER; }
    if (off1.update(!worn, now, WEAR_OFF_CAUTION_MS)) { *why = "안전모 미착용"; return CAUTION; }
    return NORMAL;
  }
};
