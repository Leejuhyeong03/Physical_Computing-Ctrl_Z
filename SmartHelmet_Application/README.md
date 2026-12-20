# 스마트 안전모 — 펌웨어 + 관리자 iOS 앱

```
firmware/SmartHelmet/   ESP32-C3 Super Mini 펌웨어 (Arduino)
  SmartHelmet.ino       센서 읽기 · 판단 · LED/부저/진동 · BLE 전송
  Config.h              핀 배치, 모든 판단 기준값 (실측 후 여기만 고치면 됨)
  Protocol.h            BLE 통신 규약 (iOS HelmetProtocol.swift 와 짝)
ios/                    관리자 앱 (SwiftUI, iOS 18+, iPhone 15 Pro)
```

## 0. 현재 배선 (2026-12-13, 설계도 PDF와 다름)

| 핀 | 연결 | | 핀 | 연결 |
|---|---|---|---|---|
| 0 | GSR | | 6 | I²C SDA (MAX30102·MPU-9250·VL53L1X) |
| 1 | MQ-3 (분배 후) | | 7 | 빨강 LED (초록·노랑 없음) |
| 2 | DS18B20 (현재 미연결) | | 10 | 부저 *(PDF 기준, 미확인)* |
| 3 | GPS TX (9600) — 호흡 밴드 대신 | | 20 | 진동모터 *(PDF 기준, 미확인)* |
| 4 | DHT22 | | 21 | 버튼 *(PDF 기준, 미확인)* |
| 5 | I²C SCL | | | |

호흡수는 가슴 밴드 대신 MAX30102 신호로 추정한다. 핀은 `Config.h`에서 바꾼다.

## 1. 펌웨어 올리기

1. Arduino IDE → 라이브러리 매니저에서 설치 (이 Mac에는 이미 설치됨):
   OneWire, DallasTemperature, DHT sensor library, Adafruit Unified Sensor,
   SparkFun MAX3010x Pulse and Proximity Sensor Library, VL53L1X (Pololu), TinyGPSPlus
2. 보드: **Nologo ESP32C3 Super Mini**, `USB CDC On Boot: Enabled` (기본값)
3. 업로드 후 시리얼 모니터 115200 → 센서 인식 결과가 나온다.
   - `DS18B20 #0 주소: {...}` 중 피부쪽(A) 주소를 `Config.h`의 `SKIN_PROBE_ADDR`에 넣으면 고정
     (안 넣으면 더 따뜻한 쪽을 피부쪽으로 자동 판단)

터미널로 할 때:
```
arduino-cli compile --fqbn esp32:esp32:nologo_esp32c3_super_mini firmware/SmartHelmet
arduino-cli upload  --fqbn esp32:esp32:nologo_esp32c3_super_mini -p /dev/cu.usbmodem* firmware/SmartHelmet
```

## 2. 앱 설치 (iPhone 15 Pro)

1. 처음 한 번: `sudo xcodebuild -license accept`
2. `ios/SafetyHelmet.xcodeproj` 열기
3. Target → Signing & Capabilities → Team 에 본인 Apple ID 선택
   (Bundle ID가 겹친다고 하면 `com.smarthelmet.SafetyHelmet` 를 아무 고유 이름으로 변경)
4. iPhone을 USB로 연결 → 실행. 처음엔 iPhone 설정 → 일반 → VPN 및 기기 관리에서 개발자 신뢰
5. 블루투스·알림 권한 허용
6. (권장) Capability에 **Time Sensitive Notifications** 추가 → 집중 모드에서도 경보가 뜸

헬멧 없이 시험: 설정 탭 → 데모 모드 → 상황 선택 (시뮬레이터에서도 동작)

## 3. 동작 흐름

| 상황 | 헬멧 | 앱 |
|---|---|---|
| 정상 | 초록 LED (MQ-3 예열 90초 동안 깜빡) | 초록 카드, 수치 |
| 주의 | 노랑 LED, 짧은 진동 1번 | 주황 카드 + 알림 + 조치 가이드 |
| 위험 | 빨강 LED, 부저 1초 간격, **30초 버튼 응답 요청(진동)** | 빨강 카드 + 모든 탭 위에 "확인" 띠 |
| 비상 (탈진·SOS·무응답) | 빨강 빠른 깜빡, 부저 연속 | 진한 빨강 + 119 버튼 |
| 신호 끊김 5초 | — | 회색 카드 + 알림 (앱이 백그라운드여도) |

관리자 조치 버튼:
- **경보 확인** → 헬멧 부저만 끔 (단계가 더 올라가면 다시 울림)
- **작업자 호출** → 헬멧 진동·부저, 30초 안에 버튼을 안 누르면 "무응답" 비상
- **경보 해제** → SOS·무응답 고정 경보 해제
- **작업자 전화 / 119 신고**

작업자 버튼: 짧게 = "괜찮아요" 응답, **2초 길게 = SOS**

## 4. 판단 기준 (과호흡·스트레스 = 2안 + 정지 중 호흡)

모두 `Config.h`에 있음. 시연용 초기값이며 진단이 아닌 위험 징후 알림.

- 열탈진 주의: 추정 체온 ≥ 38.0°C (체감 ≥ 32°C이면 37.8) 또는 심박 ≥ 120 이 60초
- 열탈진 위험: ≥ 39.0°C 또는 고체온 + 고심박 60초 / 비상: 고체온 + 20초 무동작
- 과호흡·스트레스: 호흡 > 20 / 24 (정지 중만), 심박 > 110 / 140, 점수 ≥ 40 / 70, 10초 지속
  - 점수 = GSR 60% + 심박 40%. GSR은 "최근 2분 평균 대비 상승률"이라 보정 시간이 필요 없음
- 착용: VL53L1X < 35mm 8회 → 착용, > 95mm 8회 → 미착용
- 알코올: 예열 90초 후 MQ-3 > 1600 이 3초

추정 체온 = 피부 + 0.8 × (피부 − 바깥). 10분 쉬면서 착용하고 이마 체온계와 비교해 `CORE_OFFSET` 조정.

## 5. BLE 규약 요약

- 서비스 `7A1E0001-6B2C-4F3D-9E8A-5C4B3A2D1E0F`, 기기 이름 `SmartHelmet-01`
- Vitals `…0002` Read/Notify, 44바이트(v2, GPS 포함), 1초마다 + 상태가 바뀌면 즉시
- Command `…0003` Write 1바이트: 0x01 확인, 0x02 호출, 0x03 해제
- 자세한 바이트 배치는 `Protocol.h`
