// =====================================================================
//  0_config.h - 핀과 판단 기준값 (여기만 고치면 전체에 반영)
// =====================================================================
#pragma once

// ---------- 핀 (최종 회로도 v2) ----------
#define PIN_ONEWIRE  2     // DS18B20 ×2 (4.7kΩ 풀업)
#define PIN_DHT      4     // DHT22 (체감온도 계산용)
#define PIN_SDA      6     // I2C: MAX30102, MPU-9250
#define PIN_SCL      5
#define PIN_LED_R    7     // 위험·응급 표시

// ---------- 공통 ----------
#define FS_HZ               100      // MAX30102 유효 샘플링 속도 (400Hz, 4개 평균)

// ---------- 1·2. 체온 (DS18B20) ----------
#define CORE_K_DEFAULT      1.0f     // 심부체온 = A + k(A-B), 시리얼 "k=1.2"로 변경
#define CORE_STABILIZE_MS   300000UL // 붙인 뒤 5분은 판단 안 함
#define T_CAUTION           38.0f    // 열탈진 주의
#define T_CAUTION_HOT       37.8f    // 체감온도 32°C 이상일 때 주의 기준
#define HEAT_INDEX_HOT      32.0f
#define T_DANGER            39.0f    // 열사병 의심
#define HR_HEAT             120      // 열탈진에 쓰는 빠른 심박 기준
#define HR_HEAT_HOLD_MS     60000UL  // 60초 지속
#define STILL_EMERGENCY_MS  20000UL  // 고체온 + 20초 무동작 = 응급

// ---------- 3. 심박 (MAX30102) ----------
#define CONTACT_IR          30000L   // 이 이상이면 피부 접촉 (이마에서 실측 후 조정)
#define HR_MIN_BPM          40
#define HR_MAX_BPM          200
#define HR_PLAN             2        // 1 = 개인 평소값 +20, 2 = 고정 기준
#define HR_P2_CAUTION       110      // 2안
#define HR_P2_DANGER        140
#define HR_P1_DELTA         20       // 1안: 평소값 + 20
#define HR_BASELINE_MS      120000UL // 1안: 처음 2분으로 평소값 계산
#define HR_HOLD_MS          30000UL  // 이상 심박이 30초 지속되면 판단
#define HR_LOW_BPM          45       // 너무 느린 심박 (의식저하 신호)
#define HR_LOW_HOLD_MS      15000UL

// ---------- 4. 과호흡 (MAX30102 신호로 호흡수 추정) ----------
#define RR_PLAN             2        // 1 = 24회 초과 한 기준, 2 = 20 주의 / 24 위험
#define RR_P2_CAUTION       20
#define RR_P2_DANGER        24
#define RR_P1_LIMIT         24
#define RR_HOLD_MS          30000UL  // 30초 지속
#define RR_STILL_MS         10000UL  // 10초 이상 가만히 있을 때만 판단
#define RR_WINDOW_MS        60000UL  // 최근 60초 호흡 횟수로 계산

// ---------- 5. 스트레스 (Grove GSR + MAX30102) ----------
#define PIN_GSR             0        // Grove GSR SIG
#define GSR_HZ              10       // GSR 읽는 속도
#define STRESS_PLAN         2        // 1 = 개인 평소값 기준, 2 = 스트레스 지수
#define STRESS_BASELINE_MS  120000UL // 처음 2분(편안한 상태)으로 평소값 계산
#define STRESS_STILL_MS     10000UL  // 10초 이상 가만히 있을 때만 판단
#define STRESS_HOLD_MS      30000UL  // 30초 지속 → 주의, 1안은 60초 → 위험
// 1안
#define SCR_PER_MIN         3        // 분당 땀 반응 3회 이상
#define SCR_RISE            0.03f    // 평소값보다 3% 이상 갑자기 오르면 땀 반응 1회
#define RMSSD_DROP          0.5f     // 심박 간격 변화가 평소의 절반 이하
#define STRESS_HR_DELTA     20       // 평소 심박 + 20
// 2안: 지수 = GSR 60% + 심박 40%  (0~100)
#define STRESS_W_GSR        0.6f
#define STRESS_W_HR         0.4f
#define GSR_FULL_RISE       0.5f     // 피부 전도가 평소보다 50% 오르면 GSR 점수 100
#define STRESS_HR_LOW       60       // 심박 점수 0
#define STRESS_HR_HIGH      140      // 심박 점수 100
#define STRESS_IDX_CAUTION  40
#define STRESS_IDX_DANGER   70

// ---------- 6. 알코올 (MQ-3) ----------
#define PIN_MQ3             1        // MQ-3 AO (10kΩ·10kΩ 분배 후)
#define ALC_WARMUP_MS       180000UL // 히터 예열 3분 동안은 판단 안 함
#define ALC_BASELINE_MS     30000UL  // 예열 직후 30초 평균 = 깨끗한 공기 값
#define ALC_RISE_CAUTION    300      // 평소보다 300 이상 오르면 알코올 감지 (실측 후 조정)
#define ALC_RISE_DANGER     800      // 평소보다 800 이상 → 음주 의심
#define ALC_HOLD_MS         3000UL   // 3초 이상 지속
#define ALC_SATURATED       4000     // 이 이상이면 측정 한계 (분배 저항 확인)

// ---------- 7. 착용 여부 (VL53L1X) ----------
#define WEAR_MM             100      // 머리까지 10cm 이내면 착용
#define WEAR_MIN_MM         20       // 이보다 가까우면 보호필름·이물 의심 (무시)
#define WEAR_OFF_CAUTION_MS 5000UL   // 벗은 상태 5초 → 주의
#define WEAR_OFF_DANGER_MS  30000UL  // 30초 → 위험 (작업 중 안전모 미착용)

// ---------- 움직임 (MPU-9250) ----------
#define STILL_GYRO_DPS      8.0f     // 이보다 회전이 작고
#define STILL_ACC_DEV_G     0.15f    // 가속도 합이 1g ± 0.15면 '가만히'
