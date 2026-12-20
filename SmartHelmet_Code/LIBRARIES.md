# 스마트 안전모 테스트 코드 · 라이브러리 설치 정리

## 0. 먼저 할 것 (한 번만)

| 항목 | 설정 |
|---|---|
| 보드 패키지 | 보드 매니저에서 **esp32 (Espressif Systems)** 설치 ("Arduino ESP32 Boards" 아님) |
| 보드 선택 | **ESP32C3 Dev Module** |
| USB CDC On Boot | **Enabled** (꺼져 있으면 시리얼 모니터에 아무것도 안 나옴) |
| 시리얼 모니터 | **115200 baud**, 줄 끝 "새 줄" |

`Wire.h`, `WiFi.h`는 esp32 보드 패키지에 들어 있어서 따로 설치하지 않아도 된다.

## 1. 설치할 라이브러리 (총 7개)

라이브러리 매니저(왼쪽 책 아이콘)에서 검색 → 설치. "의존 라이브러리도 설치할까요?"가 나오면 **모두 설치**를 누른다.

| # | 검색어 | 고를 것 (만든 사람) | 쓰는 부품 |
|---|---|---|---|
| 1 | `OneWire` | **OneWire** (Jim Studt, Paul Stoffregen), **2.3.8 이상** | DS18B20 |
| 2 | `DallasTemperature` | **DallasTemperature** (Miles Burton) | DS18B20 |
| 3 | `DHT sensor library` | **DHT sensor library** (Adafruit) | DHT22 |
| 4 | `Adafruit Unified Sensor` | **Adafruit Unified Sensor** (Adafruit) | DHT22 (3번이 필요로 함) |
| 5 | `MAX3010x` | **SparkFun MAX3010x Pulse and Proximity Sensor Library** (SparkFun) | MAX30102 |
| 6 | `VL53L1X` | **VL53L1X** (**Pololu**) ※ SparkFun 것 아님 | VL53L1X |
| 7 | `TinyGPSPlus` | **TinyGPSPlus** (**Mikal Hart**) | NEO-6M GPS |

MPU-9250은 라이브러리 없이 레지스터를 직접 읽으므로 설치할 것이 없다.

## 2. 코드별로 필요한 라이브러리

| 코드 | 용도 | 필요한 라이브러리 |
|---|---|---|
| `board_check.ino` | 보드 자체 점검 (배선 없이) | 없음 |
| `i2c_simple.ino` | I²C 선·주소 확인 | 없음 |
| `mpu9250_test.ino` | MPU-9250 단독 | 없음 |
| `ds18b20_test.ino` | DS18B20 단독 | 1, 2 |
| `i2c_test.ino` | MPU-9250 + VL53L1X | 6 |
| `step_test.ino` | 조립하면서 하나씩 확인 | 1~7 전부 |
| `hardware_test.ino` | 다 꽂은 뒤 전체 점검 | 1~7 전부 |
| `heat_module.ino` | 열탈진 판단 (내 파트) | 1, 2, 3, 4, 5 |

## 3. 자주 나는 오류

| 오류 메시지 | 원인 · 해결 |
|---|---|
| `OneWire.h: No such file or directory` | 1번 미설치. 다른 `○○.h`도 같은 방식으로 해당 라이브러리 설치 |
| `'VL53L1X' does not name a type` 또는 함수 이름 오류 | SparkFun VL53L1X를 설치함 → Pololu 것으로 교체 |
| `dfu-util` / `No DFU capable USB device` | 보드를 Arduino Nano ESP32로 고름 → ESP32C3 Dev Module |
| `Could not open COM5` | 포트 번호가 바뀜 → 도구 → 포트에서 다시 선택, 시리얼 모니터 닫고 업로드 |
| `'v' does not name a type` 등 마지막 줄 오류 | 붙여 넣을 때 글자가 딸려 들어감 → 맨 끝 줄 정리 |
| 업로드는 되는데 시리얼에 아무것도 안 나옴 | USB CDC On Boot → **Enabled** 후 다시 업로드 |

## 4. 핀 (현재 기준)

| 핀 | 연결 |
|---|---|
| GPIO0 | GSR SIG |
| GPIO1 | MQ-3 AO (10kΩ·10kΩ 분배 후) |
| GPIO2 | DS18B20 DQ(DAT) (4.7kΩ로 3.3V 풀업) |
| GPIO3 | GPS TX |
| GPIO4 | DHT22 OUT |
| **GPIO6 / GPIO5** | **I²C SDA / SCL** (MAX30102, MPU-9250, VL53L1X) |
| GPIO7 | 빨강 LED (220Ω) |
