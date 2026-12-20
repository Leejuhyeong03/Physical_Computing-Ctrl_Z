// =====================================================================
//  MPU-9250 단독 테스트 (ESP32-C3 Super Mini)
//  보드 설정: ESP32C3 Dev Module, USB CDC On Boot = Enabled
//  라이브러리 필요 없음 (Wire만 사용)
//
//  배선: VCC → 3.3V, GND → GND, SCL → GPIO5, SDA → GPIO6
//        AD0·INT·NCS·FSYNC·EDA·ECL은 비워 둠
//
//  확인하는 것
//   1) I2C에서 0x68이 보이는지
//   2) 칩 이름 (WHO_AM_I): 진짜 MPU-9250인지, 6500/6050인지
//   3) 나침반(AK8963)이 있는지 → 있으면 진짜 9축
//   4) 1초마다 가속도·자이로·온도 출력 + 움직임/충격/가만히 판단
//
//  테스트 방법
//   - 책상에 평평하게 두기  → 가속도 합 약 1.00g, 자이로 0 근처, "가만히"
//   - 손으로 기울이기/돌리기 → 자이로 값이 커지고 "움직임"
//   - 톡 치거나 떨어뜨리는 흉내 → "충격!" (2.5g 이상)
//   - 20초 가만히 두기       → "20초 이상 무동작" (열탈진 응급 판단에 쓰는 조건)
// =====================================================================

#include <Wire.h>

#define PIN_SDA 6
#define PIN_SCL 5
#define MPU     0x68
#define MAG     0x0C      // AK8963 (MPU-9250 안의 나침반)

const float STILL_DPS  = 8.0;    // 이보다 회전이 작으면 '가만히'
const float IMPACT_G   = 2.5;    // 이보다 크면 '충격'
const uint32_t STILL_MS = 20000; // 무동작 판단 시간

float accelLsb = 4096;   // ±8g
float gyroLsb  = 65.5;   // ±500°/s
bool hasMag = false;
uint32_t stillSince = 0;

void writeReg(uint8_t dev, uint8_t reg, uint8_t val) {
  Wire.beginTransmission(dev); Wire.write(reg); Wire.write(val); Wire.endTransmission();
}
int readReg(uint8_t dev, uint8_t reg) {
  Wire.beginTransmission(dev); Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return -1;
  if (Wire.requestFrom(dev, (uint8_t)1) != 1) return -1;
  return Wire.read();
}

void setup() {
  Serial.begin(115200);
  delay(800);
  Serial.println("\n===== MPU-9250 테스트 =====");
  Wire.begin(PIN_SDA, PIN_SCL);

  // 1) 스캔
  Serial.println("[1] I2C 스캔 (SDA 6, SCL 5)");
  bool found68 = false;
  for (uint8_t a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) {
      Serial.printf("    0x%02X 발견\n", a);
      if (a == MPU) found68 = true;
      if (a == 0x69) Serial.println("    → 0x69: AD0 핀이 3.3V에 연결됨. 비워 두거나 GND로");
    }
  }
  if (!found68) {
    Serial.println("    0x68 없음 → SDA·SCL이 바뀌었는지, VCC 3.3V·GND, 납땜 확인");
    Serial.println("    (다른 I2C 센서를 빼고 이것만 꽂아서 다시 시도)");
    while (true) delay(1000);
  }

  // 2) 칩 이름
  int who = readReg(MPU, 0x75);
  const char* name = "알 수 없음";
  if (who == 0x71) name = "MPU-9250 (정품)";
  else if (who == 0x73) name = "MPU-9255";
  else if (who == 0x70) name = "MPU-6500 (나침반 없는 칩, GY-6500과 같음)";
  else if (who == 0x68) name = "MPU-6050";
  Serial.printf("[2] WHO_AM_I = 0x%02X → %s\n", who, name);
  Serial.println("    어떤 칩이든 가속도·자이로는 똑같이 쓸 수 있음");

  // 설정: 깨우기, ±8g, ±500°/s, 저역필터
  writeReg(MPU, 0x6B, 0x00); delay(100);
  writeReg(MPU, 0x1A, 0x03);
  writeReg(MPU, 0x1B, 0x08);
  writeReg(MPU, 0x1C, 0x10);

  // 3) 나침반 확인 (바이패스 켜면 0x0C에 AK8963이 보임)
  writeReg(MPU, 0x37, 0x02); delay(10);
  int magWho = readReg(MAG, 0x00);
  hasMag = (magWho == 0x48);
  Serial.printf("[3] 나침반 AK8963: %s\n", hasMag ? "있음 (진짜 9축)" : "없음 (6축 칩이거나 복제품, 이 프로젝트엔 문제없음)");

  Serial.println("\n[4] 1초마다 출력: 가속도 X Y Z (g) | 합 | 자이로 (°/s) | 칩 온도 | 판단");
  stillSince = millis();
}

void loop() {
  static uint32_t last = 0;
  static float peakG = 0;

  Wire.beginTransmission(MPU); Wire.write(0x3B);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom((uint8_t)MPU, (uint8_t)14) != 14) {
    Serial.println("! 읽기 실패: 선이 빠졌는지 확인");
    delay(500); return;
  }
  int16_t v[7];
  for (int i = 0; i < 7; i++) v[i] = (Wire.read() << 8) | Wire.read();

  float ax = v[0] / accelLsb, ay = v[1] / accelLsb, az = v[2] / accelLsb;
  float gx = v[4] / gyroLsb,  gy = v[5] / gyroLsb,  gz = v[6] / gyroLsb;
  float a = sqrt(ax * ax + ay * ay + az * az);
  float g = sqrt(gx * gx + gy * gy + gz * gz);
  float tempC = v[3] / 333.87 + 21.0;     // MPU-9250/6500 기준 (6050이면 약간 다르게 나옴)

  if (a > peakG) peakG = a;                // 1초 사이 가장 큰 충격을 잡아 둠
  if (g > STILL_DPS || fabs(a - 1.0) > 0.15) stillSince = millis();

  if (millis() - last < 1000) { delay(10); return; }
  last = millis();

  uint32_t stillFor = millis() - stillSince;
  const char* state;
  if (peakG >= IMPACT_G)       state = "충격!";
  else if (stillFor >= STILL_MS) state = "20초 이상 무동작";
  else if (stillFor >= 1000)   state = "가만히";
  else                         state = "움직임";

  Serial.printf("%5.2f %5.2f %5.2f | %4.2fg | %6.1f | %4.1f°C | %s",
                ax, ay, az, a, g, tempC, state);
  if (stillFor >= 1000) Serial.printf(" (%lu초째)", (unsigned long)(stillFor / 1000));
  if (peakG >= IMPACT_G) Serial.printf(" 최대 %.1fg", peakG);
  Serial.println();
  peakG = 0;
}
