// ============================================================
//  헬멧 ↔ iOS 앱 BLE 통신 규약 (버전 4)
//  이 파일을 바꾸면 iOS 앱의 HelmetProtocol.swift 도 같이 바꿔야 한다.
// ============================================================
#pragma once
#include <stdint.h>

#define HELMET_NAME_PREFIX   "SmartHelmet-"   // 광고 이름 = 접두사 + 헬멧 번호 두 자리 (Config.h HELMET_ID)
#define HELMET_SERVICE_UUID  "7a1e0001-6b2c-4f3d-9e8a-5c4b3a2d1e0f"
#define VITALS_CHAR_UUID     "7a1e0002-6b2c-4f3d-9e8a-5c4b3a2d1e0f"  // Read + Notify (1초마다, 경보 단계가 바뀌면 즉시)
#define COMMAND_CHAR_UUID    "7a1e0003-6b2c-4f3d-9e8a-5c4b3a2d1e0f"  // Write (관리자 명령 1바이트)

#define PROTOCOL_VERSION 4   // 2: GPS (44) / 3: 자세 (48) / 4: 위험 신호 8종 원인 비트 + 헬멧 번호 (50바이트)

// ---- 경보 단계 ----
enum Level : uint8_t {
  LV_NORMAL    = 0,  // 정상
  LV_CAUTION   = 1,  // 주의
  LV_DANGER    = 2,  // 위험
  LV_EMERGENCY = 3,  // 비상
};

// ---- flags (상태 비트) ----
#define FLAG_WORN           (1u << 0)  // 헬멧 착용 중
#define FLAG_MOVING         (1u << 1)  // 움직이는 중 (GY-6500)
#define FLAG_BAND           (1u << 2)  // 호흡 밴드 연결됨 (현재 배선에는 없음 → 항상 0)
#define FLAG_MQ3_READY      (1u << 3)  // MQ-3 예열 끝
#define FLAG_HR_VALID       (1u << 4)  // 심박 값 유효 (이마 접촉 OK)
#define FLAG_WAIT_RESPONSE  (1u << 5)  // 작업자 버튼 응답 대기 중 (30초)
#define FLAG_MANAGER_ACK    (1u << 6)  // 관리자가 현재 경보를 확인함 (부저 꺼짐)

// ---- causes (경보 원인 비트, uint16) — 위험 신호 8종 + 작업자 응답 ----
// 1) 열탈진
#define CAUSE_HEAT_EXH_CAUTION (1u << 0)   // 주의: 추정 체온 38.0 (체감 32↑이면 37.8) 이상 또는 심박 120+ 60초
#define CAUSE_HEAT_EXH_DANGER  (1u << 1)   // 위험: 체온 주의 + 심박 120+ 60초
// 2) 열사병
#define CAUSE_HEATSTROKE       (1u << 2)   // 위험: 추정 체온 39.0 이상
// 3) 심박 (2안)
#define CAUSE_HR_CAUTION       (1u << 3)   // 주의: 110 초과 10초
#define CAUSE_HR_DANGER        (1u << 4)   // 위험: 140 초과 10초
// 4) 과호흡 (2안, 정지 중일 때만)
#define CAUSE_HYPER_CAUTION    (1u << 5)   // 주의: 호흡 20회 초과 10초
#define CAUSE_HYPER_DANGER     (1u << 6)   // 위험: 호흡 24회 초과 10초
// 5) 스트레스 (GSR 60% + 심박 40%)
#define CAUSE_STRESS_CAUTION   (1u << 7)   // 주의: 점수 40 이상 10초
#define CAUSE_STRESS_DANGER    (1u << 8)   // 위험: 점수 70 이상 10초
// 6) 알코올
#define CAUSE_ALCOHOL          (1u << 9)   // 위험: MQ-3 기준 초과 3초
// 7) 착용 여부
#define CAUSE_NOT_WORN         (1u << 10)  // 주의: 헬멧 미착용
// 8) 실신 및 의식 저하
#define CAUSE_SYNCOPE          (1u << 11)  // 비상: 쓰러짐(충격·급격한 기울어짐) 후 누운 채 10초 무동작
#define CAUSE_LOW_CONSCIOUS    (1u << 12)  // 비상: 고체온 + 20초 무동작 / 고체온 중 심박 소실·급감 / 천천히 기운 채 30초 무동작
// 작업자 응답
#define CAUSE_SOS              (1u << 13)  // 비상: 작업자 SOS (버튼 2초 길게)
#define CAUSE_NO_RESPONSE      (1u << 14)  // 비상: 위험 경보·호출 후 30초 무응답

// ---- 관리자 명령 (Command 특성에 1바이트 쓰기) ----
#define CMD_ACK    0x01  // 경보 확인: 헬멧 부저를 끈다 (LED·진동은 유지)
#define CMD_CALL   0x02  // 호출: 진동+부저로 작업자를 부르고 30초 안에 버튼 응답을 요구
#define CMD_CLEAR  0x03  // 해제: SOS·무응답 고정 경보를 해제
#define CMD_CALIBRATE 0x04  // 기준 자세 보정: 작업자가 똑바로 서서 가만히 있을 때 누른다

// 값이 없을 때 넣는 값
#define INVALID_I16  ((int16_t)-32768)
#define INVALID_U16  ((uint16_t)0xFFFF)
#define INVALID_U8   ((uint8_t)0xFF)

// ---- GPS 상태 비트 (gpsFlags) ----
#define GPS_DATA   (1u << 0)  // GPS 모듈에서 데이터가 들어오고 있음 (배선 OK)
#define GPS_FIX    (1u << 1)  // 지금 위치 유효 (10초 안에 받은 위치)

// ---- 자세 상태 비트 (postureFlags) ----
#define POSTURE_CALIBRATED (1u << 0)  // 기준 자세가 저장돼 있음
#define POSTURE_LYING      (1u << 1)  // 기준에서 60° 넘게 기움 (누운 자세)
#define POSTURE_FALL       (1u << 2)  // 쓰러짐 감지 후 아직 일어나지 않음

// ---- Vitals 패킷 (리틀 엔디언, 50바이트) ----
struct __attribute__((packed)) VitalsPacket {
  uint8_t  version;      // 0  PROTOCOL_VERSION
  uint8_t  seq;          // 1  보낼 때마다 +1
  uint8_t  level;        // 2  Level
  uint8_t  flags;        // 3  FLAG_*
  uint16_t causes;       // 4  CAUSE_*
  int16_t  skinTemp;     // 6  DS18B20 A (피부쪽), °C × 100
  int16_t  outerTemp;    // 8  DS18B20 B (바깥쪽), °C × 100
  int16_t  coreTemp;     // 10 추정 체온, °C × 100
  int16_t  ambientTemp;  // 12 DHT22 기온, °C × 100
  int16_t  heatIndex;    // 14 체감온도, °C × 100
  uint16_t humidity;     // 16 DHT22 습도, % × 10
  uint8_t  heartRate;    // 18 bpm
  uint8_t  respRate;     // 19 회/분
  uint8_t  stressScore;  // 20 0~100 (GSR 60% + 심박 40%)
  uint8_t  gsrScore;     // 21 0~100 (최근 2분 대비 피부전도 상승)
  uint16_t alcoholRaw;   // 22 MQ-3 ADC (0~4095)
  uint16_t distanceMm;   // 24 VL53L1X 머리까지 거리
  uint16_t responseLeft; // 26 응답 대기 남은 초 (대기 아니면 0)
  uint32_t uptimeS;      // 28 부팅 후 초
  int32_t  latE7;        // 32 위도 × 1e7. 위험·비상 경보일 때만 채움 (평소·위치 없음 = 0)
  int32_t  lonE7;        // 36 경도 × 1e7
  uint8_t  satellites;   // 40 위성 수 (모르면 0xFF)
  uint8_t  gpsFlags;     // 41 GPS_*
  uint16_t fixAgeS;      // 42 마지막 위치를 받은 뒤 지난 초 (없으면 0xFFFF)
  uint8_t  tiltDeg;      // 44 기준 자세에서 기운 각도 0~180 (모르면 0xFF)
  uint8_t  postureFlags; // 45 POSTURE_*
  uint16_t stillS;       // 46 움직임 없이 지난 초 (최대 65534)
  uint8_t  helmetId;     // 48 헬멧 번호 (Config.h HELMET_ID) → 앱이 작업자와 짝지음
  uint8_t  reserved;     // 49 0
};
static_assert(sizeof(VitalsPacket) == 50, "VitalsPacket must be 50 bytes");
