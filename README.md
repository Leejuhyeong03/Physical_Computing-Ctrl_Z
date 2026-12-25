# Physical_Computing-Ctrl_Z

**밀폐공간 작업자 사고예방 스마트 안전모**
중앙대학교 피지컬컴퓨팅 팀 프로젝트 · Team Ctrl_Z

맨홀, 탱크, 지하 피트 같은 밀폐공간에서는 작업자가 자기 상태를 객관적으로 알기 어렵고, 쓰러져도 바로 발견되지 않는다.
이 프로젝트는 안전모 안에 센서를 넣어 작업자의 체온·심박·호흡·스트레스·음주·착용 상태를 계속 측정하고,
위험 징후가 보이면 **헬멧(1차 알림)**과 **관리자 iPhone 앱(2차 알림)**으로 바로 알린다.

> 의료 기기가 아니다. 모든 판단 기준은 시연용 초기값이며, 진단이 아닌 **위험 징후 알림**이 목적이다.

---

## 시스템 구성

```
 [스마트 안전모]                                      [관리자 iPhone 앱]
  ESP32-C3 Super Mini                                  SwiftUI (iOS 18+)
  ├ 센서 측정 (1초마다)                                 ├ 작업자별 상태 카드
  ├ 위험 단계 판단 (정상·주의·위험·비상)   ── BLE ──▶   ├ 경보 알림 + 조치 가이드
  ├ 헬멧 LED 표시                                       ├ 경보 확인 / 작업자 호출 / 119
  └ GPS 위치(입구 기록)                                 └ 신호 끊김 감지
```

## 감지 항목과 센서

| # | 항목 | 센서 | 판단 방식 (요약) |
|---|---|---|---|
| 1 | 열탈진 | DS18B20 ×2 (심부체온 추정) | 추정 체온 38.0°C 이상(체감 32°C 이상이면 37.8°C) 또는 심박 120 이상 60초 |
| 2 | 열사병 | DS18B20 ×2 | 39.0°C 이상 → 위험, 고체온 + 20초 무동작 → 비상 |
| 3 | 심박 | MAX30102 (이마) | 110 / 140 bpm 초과 지속 |
| 4 | 과호흡 | MAX30102 (호흡수 추정) | 가만히 있을 때 분당 20 / 24회 초과 |
| 5 | 스트레스 | Grove GSR + MAX30102 | 점수 = GSR 60% + 심박 40%, 40 / 70 이상 |
| 6 | 알코올 | MQ-3 | 예열 후 기준값 초과 3초 |
| 7 | 착용 여부 | VL53L1X (머리까지 거리) | 일정 거리 이내 = 착용 |
| 8 | 실신·의식저하 | MPU-9250 (+ MAX30102) | 충격·무동작, 심박 소실·급감 |
| – | 현장 위치 | NEO-6M GPS | 밀폐공간 입구 위치 기록 |
| – | 환경 | DHT22 | 기온·습도 → 체감온도 |

### 심부체온 추정 (DS18B20 두 개)

```
[이마 피부]─[A]─[폼 양면테이프 5mm]─[B]─[헬멧 안 공기]
추정 심부체온 ≈ A + k × (A − B)
```
몸의 열이 폼을 지나며 A와 B에 온도 차이가 생기고, 그 차이로 몸속 온도를 추정한다.
원리 그림: `SmartHelmet_Code/1_blueprints/ds18b20_core_temp.png`

## 하드웨어

| 부품 | 수량 | 용도 |
|---|---|---|
| ESP32-C3 Super Mini | 1 | 메인 보드 (Wi-Fi·BLE 내장) |
| DS18B20 + 4.7kΩ | 2 + 1 | 심부체온 추정 |
| DHT22 (3핀 모듈) | 1 | 온습도 |
| MAX30102 | 1 | 심박·호흡 추정 |
| MPU-9250 | 1 | 움직임·충격 |
| VL53L1X | 1 | 착용 감지 |
| Grove GSR | 1 | 피부 전도도 |
| MQ-3 + 10kΩ ×2 | 1 + 2 | 알코올 (5V 출력을 반으로 낮춰 입력) |
| NEO-6M GPS | 1 | 현장 위치 |
| 빨강 LED + 220Ω | 1 + 1 | 위험 표시 |
| 5V 보조배터리 | 1 | 전원 (USB-C) |

### 핀 배치 (현재 배선)

| GPIO | 연결 | GPIO | 연결 |
|---|---|---|---|
| 0 | Grove GSR SIG | 5 | I²C SCL |
| 1 | MQ-3 AO (10kΩ·10kΩ 분배 후) | 6 | I²C SDA (MAX30102·MPU-9250·VL53L1X) |
| 2 | DS18B20 ×2 DQ (4.7kΩ 풀업) | 7 | 빨강 LED |
| 3 | NEO-6M GPS TX | 3.3V | 센서 전원 (+ 레일) |
| 4 | DHT22 OUT | 5V | MQ-3 VCC |

- I²C는 처음에 GPIO 8·9를 썼으나, 두 핀이 부팅 모드에 영향을 줘서 **6·5번으로 옮겼다.**
- 호흡 밴드는 설계에서 빼고 그 자리(GPIO3)에 GPS를 넣었다. 호흡수는 MAX30102 신호로 추정한다.

## 저장소 구조

```
Physical_Computing-Ctrl_Z/
├ SmartHelmet_Code/              설계도와 단계별 테스트·판단 코드
│ ├ 1_blueprints/                최종 설계도(HTML), 회로·원리 그림
│ ├ 2_board_wiring_tests/        부품 하나씩 확인
│ │  ├ board_check                 보드 자체 점검 (배선 없이)
│ │  ├ i2c_simple / i2c_test       I²C 선·주소 확인
│ │  ├ mpu9250_test                MPU-9250 단독
│ │  └ ds18b20_test                DS18B20 단독 (풀업·응답 진단)
│ ├ 3_assembly_checks/           조립하면서 확인
│ │  ├ step_test                   번호 순서대로 하나씩 조립·통과 확인
│ │  ├ hardware_test               전체 센서 값 한 번에 출력
│ │  └ diagnose                    센서별 원인 자동 진단
│ ├ 4_judgment/                  판단 로직
│ │  ├ smart_helmet_vitals         1~7번 항목을 센서별 모듈로 분리
│ │  └ heat_module                 열탈진·열사병 단독 모듈
│ ├ 5_early_prototypes/          Wokwi·Tinkercad 시뮬레이션 (초기 보드 기준)
│ └ LIBRARIES.md                 코드별 필요한 라이브러리
│
└ SmartHelmet_Application/       최종 펌웨어 + 관리자 iOS 앱
  ├ firmware/SmartHelmet/        센서 → 판단 → LED → BLE 전송
  │  ├ Config.h                    핀·판단 기준값
  │  └ Protocol.h                  BLE 통신 규약
  ├ ios/                         SwiftUI 관리자 앱 (데모 모드 포함)
  └ README.md                    펌웨어 업로드·앱 설치 방법
```

## 시작하기

### 1. 개발 환경
- Arduino IDE → 보드 매니저에서 **esp32 (Espressif Systems)** 설치
- 보드: **ESP32C3 Dev Module**, `USB CDC On Boot: Enabled` (꺼져 있으면 시리얼 출력이 안 보임)
- 시리얼 모니터: **115200 baud**
- 라이브러리 7개: OneWire, DallasTemperature, DHT sensor library, Adafruit Unified Sensor,
  SparkFun MAX3010x, VL53L1X (**Pololu**), TinyGPSPlus — 자세한 내용은 `SmartHelmet_Code/LIBRARIES.md`

### 2. 추천 진행 순서
1. `board_check` — 보드가 살아 있는지 (USB만 꽂고)
2. `step_test` — 설계도 순서대로 부품을 하나씩 꽂으며 통과 확인
3. `diagnose` 또는 `hardware_test` — 전체 점검, 문제 원인 확인
4. `smart_helmet_vitals` — 항목별 판단 동작 확인 (시리얼 출력)
5. `SmartHelmet_Application/firmware` + iOS 앱 — 최종 시연 (BLE 연동)

앱 설치와 BLE 규약은 [`SmartHelmet_Application/README.md`](SmartHelmet_Application/README.md) 참고. 

## 경보 단계

| 단계 | 헬멧 | 관리자 앱 |
|---|---|---|
| 정상 | – | 초록 카드, 실시간 수치 |
| 주의 | 표시 | 주황 카드 + 알림 + 조치 가이드 |
| 위험 | 빨강 LED 켜짐 | 빨강 카드 + 확인 요청 |
| 비상 | 빨강 LED 빠르게 깜빡임 | 진한 빨강 + 119 버튼 |
| 신호 끊김 | – | 회색 카드 + 알림 |

## 알려진 한계 / 남은 작업

- **DS18B20:** 실물 테스트에서 아직 응답을 받지 못함. 연결이 안 되면 열 판단은 심박 기준으로만 동작한다.
- **MAX30102:** 초기 오배선 뒤 과열 이력이 있어, 손가락 IR 값으로 상태 재확인 필요.
- **VL53L1X:** 센서 창 보호필름을 떼야 정상 거리가 나온다.
- **MQ-3:** 예열 중엔 값이 높다. 알코올 기준은 예열 후 실측으로 다시 정해야 한다.
- **호흡수:** MAX30102 신호로 추정한 값이라 전용 호흡 센서보다 정확도가 낮다 (경향 파악용).
- **판단 기준:** `SmartHelmet_Code`의 판단 모듈과 `SmartHelmet_Application` 펌웨어는 일부 기준값이 다르다
  (예: 심부체온 보정 k, 알코올·착용 기준). 최종 시연은 `SmartHelmet_Application/firmware/SmartHelmet/Config.h` 값을 따른다.
- 펌웨어의 부저·진동모터·버튼 핀(GPIO 10·20·21)은 초기 설계도 기준이며 실제 배선 확인이 필요하다.
- 밀폐공간 안에서는 GPS·BLE 신호가 약해질 수 있어, 실제 현장에는 입구 중계기가 필요하다.
