// ============================================================
//  핀 배치와 판단 기준 (설계도 "통합 핀 연결표", "기능별 판단 기준")
//  모든 기준은 시연용 초기값이다. 실측해서 여기 숫자만 바꾸면 된다.
// ============================================================
#pragma once

// ---------------- 헬멧 번호 ----------------
// 헬멧마다 다른 번호로 올린다 → BLE 이름 "SmartHelmet-01", "SmartHelmet-02" ...
// 앱의 작업자 등록 화면에서 이 번호로 작업자와 헬멧을 짝짓는다.
#define HELMET_ID      1

// ---------------- 핀 (ESP32-C3 Super Mini) ----------------
// 2026-12 실제 배선 기준 (팀 diagnose.ino 와 같은 배치). 설계도 PDF와 다름:
//   I2C가 8·9 → SDA 6 / SCL 5, GPIO3은 호흡 밴드 → GPS, 초록·노랑 LED 없음
#define PIN_GSR        0   // Grove GSR SIG (ADC1)
#define PIN_MQ3        1   // MQ-3 AO, 10k·10k 분배 후 (ADC1)
#define PIN_ONEWIRE    2   // DS18B20 A·B DQ, 4.7k 풀업
#define PIN_GPS_RX     3   // GPS 모듈 TX → 이 핀 (9600bps)
#define PIN_DHT        4   // DHT22 OUT
#define PIN_SCL        5
#define PIN_SDA        6
#define PIN_LED_RED    7
#define PIN_LED_GREEN  -1  // 없음 (-1 = 사용 안 함)
#define PIN_LED_YELLOW -1  // 없음
#define PIN_BUZZER     10  // 액티브 부저 + (설계도 PDF 기준, 확인 필요)
#define PIN_VIBE       20  // 1k → 2N2222 B (설계도 PDF 기준, 확인 필요)
#define PIN_BUTTON     21  // 응답·SOS 버튼, 내부 풀업, 누르면 LOW (설계도 PDF 기준, 확인 필요)

#define GPS_BAUD       9600

// ---------------- DS18B20 ----------------
// 시리얼 모니터에 찍힌 피부쪽(A) 프로브 주소를 여기에 넣으면 고정된다.
// 모두 0이면 "두 개 중 더 따뜻한 쪽 = 피부쪽"으로 자동 판단한다.
static const uint8_t SKIN_PROBE_ADDR[8] = {0, 0, 0, 0, 0, 0, 0, 0};

// 추정 체온 = 피부 + CORE_K × (피부 − 바깥) + CORE_OFFSET
// 보정: 10분 쉬면서 착용 → 이마 체온계 값과 비교해 CORE_OFFSET 조정
#define CORE_K              0.8f
#define CORE_OFFSET         0.0f
#define SINGLE_PROBE_OFFSET 1.5f   // 프로브가 하나만 보일 때 피부 + 이 값

// ---------------- 열탈진·열사병 ----------------
#define HEAT_TEMP_CAUTION       38.0f  // 주의 체온
#define HEAT_TEMP_CAUTION_HOT   37.8f  // 체감온도가 높을 때 주의 체온
#define HEAT_INDEX_HOT          32.0f  // 이 체감온도 이상이면 위 기준 사용
#define HEAT_TEMP_DANGER        39.0f
#define HEAT_HR_HIGH            120    // 고심박
#define HEAT_HR_HOLD_MS         60000  // 고심박 60초 지속
#define EXHAUSTION_STILL_MS     20000  // 체온 주의 이상 + 무동작 20초 → 의식 저하 (비상)

// ---------------- 열사병 중 의식 저하 ----------------
#define HR_LOST_MS         10000  // 이마 접촉은 그대로인데 심박이 이만큼 안 잡히면 소실
#define HR_DROP_BPM        40     // 최근 20초 최고 심박보다 이만큼 떨어지면 급감

// ---------------- 심박 (2안) ----------------
#define HR_CAUTION         110    // bpm 초과
#define HR_DANGER          140

// ---------------- 과호흡 (2안, 정지 중일 때만) ----------------
#define RESP_CAUTION       20     // 회/분 초과
#define RESP_DANGER        24
#define RESP_MAX_VALID     50     // 이보다 큰 호흡수는 잡음으로 버림

// ---------------- 스트레스 (GSR 60% + 심박 40%) ----------------
#define STRESS_CAUTION     40     // 점수
#define STRESS_DANGER      70
#define HR_SCORE_REST      70     // 심박 점수 0점
#define HR_SCORE_MAX       140    // 심박 점수 100점
#define GSR_RISE_FULL      0.20f  // 2분 평균보다 피부전도가 20% 오르면 GSR 100점
#define GSR_CONTACT_MIN    200    // (4095 − GSR 원시값)이 이보다 작으면 피부 비접촉 → 점수 0

#define HOLD_MS            10000  // 심박·과호흡·스트레스: 순간 튐을 거르기 위해 10초 지속돼야 인정

// ---------------- 착용 (VL53L1X) ----------------
#define WEAR_ON_MM     35
#define WEAR_OFF_MM    95
#define WEAR_COUNT     8

// ---------------- 알코올 (MQ-3) ----------------
#define MQ3_WARMUP_MS    90000
#define MQ3_THRESHOLD    1600   // 맑은 공기·알코올 솜으로 실측해서 조정
#define MQ3_HOLD_MS      3000

// ---------------- 심박 (MAX30102) ----------------
#define IR_CONTACT_MIN   50000  // 이마에서 실측 후 조정

// ---------------- 움직임 (GY-6500) ----------------
#define MOVE_ON_G    0.04f   // 1초 흔들림 크기가 이 이상이면 움직임
#define MOVE_OFF_G   0.02f   // 이 이하로 내려가면 정지

// ---------------- 실신 (MPU-9250) ----------------
#define FALL_IMPACT_G         2.5f   // 이 이상 충격이면 쓰러짐 후보
#define FALL_FAST_MS          2000   // 똑바로(30° 미만)에서 이 시간 안에 60° 넘게 기울면 쓰러짐
#define TILT_UPRIGHT_DEG      30
#define TILT_LYING_DEG        60
#define SYNCOPE_STILL_MS      10000  // 쓰러진 뒤 누운 채 이만큼 무동작 → 실신 의심
#define SLUMP_STILL_MS        30000  // 쓰러짐 감지 없이 천천히 기운 경우는 더 길게
#define CALIB_STILL_MS        3000   // 보정할 때 가만히 있어야 하는 시간
#define AUTO_CALIB_MAX_DEG    35     // 착용 시 자동 보정은 저장된 기준과 이 각도 안일 때만

// ---------------- 응답 ----------------
#define RESPONSE_TIMEOUT_MS  30000  // 위험 경보·관리자 호출 후 버튼 응답 대기
#define SOS_HOLD_MS          2000   // 버튼 2초 길게 = SOS
