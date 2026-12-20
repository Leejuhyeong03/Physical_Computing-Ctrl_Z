// =====================================================================
//  0_motion_MPU9250.h - MPU-9250으로 '가만히 있은 시간' 계산
//  (열사병 응급 판단, 과호흡 판단 조건에 씀)
// =====================================================================
#pragma once
#include "0_common.h"
#include "0_config.h"

struct Motion {
  float accG = 1, gyroDps = 0;
  uint32_t stillSince = 0;
  bool still = false;

  void update(float aG, float gDps, uint32_t now) {
    accG = aG; gyroDps = gDps;
    bool s = gDps < STILL_GYRO_DPS && fabsf(aG - 1.0f) < STILL_ACC_DEV_G;
    if (s && !still) stillSince = now;
    still = s;
  }
  uint32_t stillMs(uint32_t now) const { return still ? now - stillSince : 0; }
};
